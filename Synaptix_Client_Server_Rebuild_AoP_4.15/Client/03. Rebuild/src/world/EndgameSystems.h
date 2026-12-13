#pragma once

#include "core/MathTypes.h"
#include "net/PacketCodecs.h"
#include "world/RpgSystems.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::world
{
inline constexpr std::size_t kMaxPartyMembers = 8;
inline constexpr std::size_t kMaxMauSlots = 4;
inline constexpr std::size_t kMaxFriends = 50;

enum class PartyLootRule : std::uint8_t
{
    FreeForAll = 0,
    RoundRobin = 1,
    LeaderOnly = 2
};

enum class AnimusClass : std::uint8_t
{
    Paimon = 0,
    Hecate = 1,
    Inanna = 2,
    Isis = 3
};

enum class AnimusStance : std::uint8_t
{
    Follow = 0,
    Attack = 1,
    Hold = 2
};

enum class ChipWarPhase : std::uint8_t
{
    Peace = 0,
    WarActive = 1,
    MiningPeriod = 2
};

struct PartyMemberState
{
    std::uint32_t serial = 0;
    std::string name;
    float hpRatio = 1.0f;
    float fpRatio = 1.0f;
    float spRatio = 1.0f;
    std::uint8_t level = 1;
    std::uint8_t mapIndex = 0;
    float x = 0.0f;
    float z = 0.0f;
    bool leader = false;
    std::vector<std::uint16_t> activeBuffs;
    bool online = true;
};

struct PendingPartyInvite
{
    bool pending = false;
    std::uint16_t inviterIndex = 0;
    std::uint32_t inviterSerial = 0;
    std::string inviterName;
};

struct GuildMemberEntry
{
    std::uint32_t serial = 0;
    std::string name;
    std::uint8_t level = 1;
    std::uint32_t pvpPoints = 0;
    std::uint8_t classCode = 0;
    std::uint8_t rank = 1;
    bool online = false;
};

struct GuildAllianceEntry
{
    std::uint8_t slot = 0;
    std::uint8_t relationState = 0;
    std::string guildName;
    std::string masterName;
};

struct GuildState
{
    bool inGuild = false;
    std::string name;
    std::uint8_t grade = 1;
    std::uint32_t emblemCode = 0;
    std::uint32_t guildPoints = 0;
    std::string gvgOpponent;
    std::uint32_t guildSerial = 0;
    std::uint64_t guildDalant = 0;
    std::uint64_t guildGold = 0;
    std::uint8_t selfRank = 1;
    std::vector<GuildMemberEntry> members;
    std::vector<GuildAllianceEntry> alliances;
    std::vector<std::string> battleOpponents;
};

struct BuddyEntry
{
    std::uint32_t serial = 0;
    std::string name;
    bool online = false;
    std::uint8_t mapIndex = 0xFFu;
    std::uint8_t zoneIndex = 0xFFu;
};

struct PendingBuddyRequest
{
    bool pending = false;
    std::uint16_t requesterIndex = 0;
    std::uint32_t requesterSerial = 0;
    std::string requesterName;
};

struct DungeonGateState
{
    bool gateSpawned = false;
    bool gateOpen = false;
    bool inDungeon = false;
    std::uint16_t gateRecIndex = 0;
    std::uint32_t gateSerial = 0;
    std::uint8_t mapIndex = 0;
    float remainingSec = 0.0f;
    std::uint16_t missionProgress = 0;
    std::uint16_t missionTarget = 0;
    std::uint8_t lastErrorCode = 0;
    std::uint8_t currentStage = 0;
    bool missionCleared = false;
    bool missionFailed = false;
    std::vector<std::uint8_t> unlockedPortals;
};

struct CashShopState
{
    bool open = false;
    std::uint32_t cashBalance = 0;
    std::uint8_t lastErrorCode = 0;
    std::uint32_t lastPurchasedItemCode = 0;
    std::vector<net::CashShopScheduleEntry> scheduleItems;
};

struct PatriarchCandidateState
{
    std::uint8_t classRank = 0;
    double score = 0.0;
    std::uint32_t serial = 0;
    std::string name;
    std::string guildName;
};

struct PatriarchRankState
{
    std::uint8_t rank = 0;
    std::string name;
    std::string guildName;
    std::uint32_t votesOrSerial = 0;
};

struct PatriarchState
{
    std::string archonName;
    std::uint8_t taxRatePercent = 5;
    std::uint32_t votedCandidateSerial = 0;
    std::vector<PatriarchCandidateState> candidates;
    std::vector<PatriarchRankState> ranks;
    std::vector<std::string> winners;
    std::uint8_t lastErrorCode = 0;
    bool pollActive = false;
    std::uint32_t activeVoteSerial = 0;
    std::string activeVoteMessage;
    std::uint16_t activeVoteYes = 0;
    std::uint16_t activeVoteNo = 0;
};

enum class TransportShipPhase : std::uint8_t
{
    Idle = 0,
    Scheduled = 1,
    Arrived = 2,
    Docked = 3,
    Departed = 4
};

struct TransportShipState
{
    TransportShipPhase phase = TransportShipPhase::Idle;
    std::uint8_t shipStateCode = 0;
    bool arrived = false;
    std::uint8_t portIndex = 0;
    std::uint32_t remainingSec = 0;
    float countdownAccumSec = 0.0f;
    bool boarded = false;
    std::uint32_t ticketsConsumed = 0;
};

struct MailMessage
{
    std::uint32_t mailId = 0;
    std::string sender;
    std::string subject;
    std::string body;
    std::uint64_t attachedDalant = 0;
    bool read = false;
    std::string recipient;
    bool hasAttachment = false;
    std::uint8_t attachTableCode = 0xFFu;
    std::uint16_t attachItemIndex = 0xFFFFu;
    std::uint32_t attachQuantityOrDur = 0;
    std::uint32_t attachUpgradeBits = 0xFFFFFFFFu;
    bool attachmentClaimed = false;
    std::uint8_t mailState = 0;
};

struct MauUnitSlot
{
    bool owned = false;
    std::uint16_t frameCode = 0;
    std::array<std::uint16_t, 6> parts{};
    std::uint32_t durability = 1000;
    std::uint32_t maxDurability = 1000;
    std::uint32_t ammoMain = 200;
    std::uint32_t boosterFuel = 100;
    std::uint32_t unitSerial = 0;
    std::array<std::uint32_t, 6> partDurabilities{1000, 1000, 1000, 1000, 1000, 1000};
    std::uint32_t ammoSub = 100;
    std::uint32_t maxAmmoMain = 200;
    std::uint32_t maxAmmoSub = 100;
    std::uint32_t maxBoosterFuel = 100;
    bool destroyed = false;
};

struct MauControllerState
{
    bool mounted = false;
    std::uint8_t activeSlot = 0;
    std::array<MauUnitSlot, kMaxMauSlots> hangar{};
    std::uint8_t lastErrorCode = 0;
};

struct AnimusState
{
    bool summoned = false;
    AnimusClass kind = AnimusClass::Isis;
    AnimusStance stance = AnimusStance::Follow;
    std::uint32_t serial = 0;
    std::uint8_t level = 1;
    std::uint32_t hp = 1000;
    std::uint32_t maxHp = 1000;
    std::uint32_t fp = 500;
    std::uint32_t maxFp = 500;
    std::uint64_t exp = 0;
    std::uint32_t targetSerial = 0;
    std::uint8_t lastErrorCode = 0;
};

struct SiegeKitState
{
    bool deployed = false;
    std::uint16_t kitItemIndex = 0;
    std::uint32_t ammo = 100;
    float transitionRemainingSec = 0.0f;
    std::uint32_t ownerSerial = 0;
    std::uint8_t siegeMode = 0;
    std::uint8_t lastErrorCode = 0;
};

struct MiningState
{
    bool active = false;
    std::uint8_t mineArea = 0;
    std::uint8_t oreType = 0;
    float batteryPercent = 100.0f;
    float tickAccumSec = 0.0f;
    std::uint32_t oresExtracted = 0;
    bool autoMiningActive = false;
    std::uint32_t autoMinerSerial = 0;
    std::uint32_t autoMinerBattery = 0;
    std::uint8_t selectedAutoOreSlot = 0xFFu;
    std::vector<std::uint16_t> autoExtractedOres;
    bool manualStartDenied = false;
};

enum class NuclearPhase : std::uint8_t
{
    Idle = 0,
    Armed = 1,
    Warning = 2,
    Launched = 3,
    Detonated = 4
};

struct NuclearMissileState
{
    NuclearPhase phase = NuclearPhase::Idle;
    std::uint8_t raceCode = 0;
    std::uint8_t missileIndex = 0;
    core::Vec3 targetPos{};
    float countdownSec = 0.0f;
    bool warningActive = false;
};

struct ChipWarState
{
    ChipWarPhase phase = ChipWarPhase::Peace;
    std::uint32_t remainingSec = 0;
    std::array<float, 3> chipHpPercent{100.0f, 100.0f, 100.0f}; // 0=Bellato, 1=Cora, 2=Accretia
    std::int8_t winningRace = -1;
    bool hskActive = false;
    std::uint32_t chipCarrierSerial = 0;
    std::array<bool, 3> nuclearAlert{false, false, false};
    std::vector<NuclearMissileState> nuclearMissiles;
    bool nuclearDropArmed = false;
    std::uint8_t activeKeeperRace = 0xFFu;
    float keeperHpPercent = 100.0f;
    std::uint8_t chipHolderRace = 0xFFu;
    std::uint32_t chipHolderSerial = 0;
    std::string chipHolderName;
    std::uint8_t mineControlRace = 0xFFu;
    bool lossCondition = false;
    std::uint16_t remainingWarMinutes = 0;
    bool holyStoneKeeperAwake = false;
};

// Manages Party, Guild, Patriarch, Friends/Mail, Bellato MAU, Cora Animus, Accretia Siege, Towers, Mining & Chip War.
class EndgameSystems
{
public:
    // Social: Party, Guild, Patriarch, Friends, Mail
    bool InviteOrAddPartyMember(const PartyMemberState& member);
    bool RemovePartyMember(std::uint32_t serial);
    bool KickPartyMember(std::uint32_t serial);
    bool SetPartyLeader(std::uint32_t serial);
    void SetPartyLootRule(PartyLootRule rule) noexcept { partyLootRule_ = rule; }
    void SetPartyLocked(bool locked) noexcept { partyLocked_ = locked; }
    [[nodiscard]] bool IsPartyLocked() const noexcept { return partyLocked_; }
    void DisbandParty() noexcept;
    void ApplyPartyDownload(PartyLootRule lootRule, bool locked, std::uint32_t leaderSerial,
                            std::vector<PartyMemberState> members);
    bool UpdatePartyMemberVitals(std::uint32_t serial, float hpRatio, float fpRatio, float spRatio) noexcept;
    bool UpdatePartyMemberBuff(std::uint32_t serial, std::uint16_t buffCode, bool isAdd);
    void RecordPartyApplicant(std::uint16_t applicantIndex, std::uint32_t applicantSerial,
                              std::string_view applicantName);
    bool AcceptOrRejectPartyApplicant(std::uint32_t applicantSerial, bool accept);
    [[nodiscard]] const std::vector<PendingPartyInvite>& PartyApplicants() const noexcept { return partyApplicants_; }
    void SetPartyError(std::uint8_t errCode) noexcept { lastPartyError_ = errCode; }
    [[nodiscard]] std::uint8_t LastPartyError() const noexcept { return lastPartyError_; }
    void ApplyPartyMemberEvent(const net::PartyMemberEvent& ev);
    void ApplyPartyExtendedEvent(const net::PartyExtendedEvent& ev);
    void RecordPendingPartyInvite(std::uint16_t inviterIndex, std::uint32_t inviterSerial,
                                  std::string_view inviterName);
    void ClearPendingPartyInvite() noexcept { pendingPartyInvite_ = {}; }
    [[nodiscard]] const PendingPartyInvite& PendingInvite() const noexcept { return pendingPartyInvite_; }
    [[nodiscard]] const std::vector<PartyMemberState>& PartyMembers() const noexcept { return party_; }
    [[nodiscard]] PartyLootRule LootRule() const noexcept { return partyLootRule_; }

    bool CreateOrJoinGuild(std::string_view name, std::uint8_t grade = 1, std::uint32_t emblem = 0);
    void LeaveGuild() noexcept { guild_ = {}; }
    void SetGuildEmblem(std::uint32_t emblemCode) noexcept { guild_.emblemCode = emblemCode; }
    void StartGuildWar(std::string_view opponentGuild);
    void ApplyGuildEvent(const net::GuildStateEvent& ev);
    void ApplyGuildDownload(std::uint32_t guildSerial, std::string_view name, std::uint8_t grade,
                            std::uint32_t emblemCode, std::uint64_t guildDalant, std::uint64_t guildGold,
                            std::uint32_t guildPoints, std::vector<GuildMemberEntry> members);
    bool SetGuildMemberRank(std::uint32_t memberSerial, std::uint8_t newRank);
    bool SetGuildMemberOnline(std::uint32_t memberSerial, bool online, std::uint8_t level = 0,
                              std::uint32_t pvpPoints = 0);
    void SetGuildMoney(std::uint64_t dalant, std::uint64_t gold) noexcept;
    void SetGuildGrade(std::uint8_t grade) noexcept;
    void SetGuildAlliances(std::vector<GuildAllianceEntry> alliances);
    void SetGuildBattleOpponents(std::vector<std::string> opponents);
    [[nodiscard]] const GuildState& Guild() const noexcept { return guild_; }

    void SetPatriarch(std::string_view archonName, std::uint8_t taxPercent);
    void SetPatriarchTaxRate(std::uint8_t taxPercent) noexcept;
    bool CastPatriarchVote(std::uint32_t candidateSerial);
    bool CastPatriarchVoteByName(std::string_view candidateName);
    void ApplyPatriarchEvent(const net::PatriarchEvent& ev);
    void ApplyVoteEvent(const net::VoteEvent& ev);
    [[nodiscard]] const PatriarchState& Patriarch() const noexcept { return patriarch_; }

    bool AddFriend(std::string_view name);
    bool RemoveFriend(std::string_view name);
    [[nodiscard]] const std::vector<std::string>& Friends() const noexcept { return friends_; }

    bool AddOrUpdateBuddy(const BuddyEntry& buddy);
    bool SetBuddyOnline(std::uint32_t serial, bool online, std::uint8_t mapIndex = 0xFFu,
                        std::uint8_t zoneIndex = 0xFFu);
    bool SetBuddyMap(std::uint32_t serial, std::uint8_t mapIndex, std::uint8_t zoneIndex);
    bool RemoveBuddyBySerial(std::uint32_t serial);
    bool RemoveBuddyByName(std::string_view name);
    [[nodiscard]] const BuddyEntry* FindBuddy(std::uint32_t serial) const noexcept;
    [[nodiscard]] const BuddyEntry* FindBuddyByName(std::string_view name) const noexcept;
    [[nodiscard]] const std::vector<BuddyEntry>& Buddies() const noexcept { return buddies_; }
    [[nodiscard]] std::size_t OnlineBuddyCount() const noexcept;
    void RecordPendingBuddyRequest(std::uint16_t requesterIndex, std::uint32_t requesterSerial,
                                   std::string_view requesterName);
    void ClearPendingBuddyRequest() noexcept { pendingBuddyRequest_ = {}; }
    [[nodiscard]] const PendingBuddyRequest& PendingBuddy() const noexcept { return pendingBuddyRequest_; }

    void ReceiveMail(MailMessage msg);
    std::uint32_t QueueOutboxMail(std::string_view recipient, std::string_view subject, std::string_view body,
                                  std::uint64_t attachedDalant = 0, std::uint8_t attachTableCode = 0xFFu,
                                  std::uint16_t attachItemIndex = 0xFFFFu, std::uint32_t attachQuantityOrDur = 0);
    bool ConfirmSentMail(std::uint32_t mailId, bool success);
    bool MarkMailRead(std::uint32_t mailId, std::string_view bodyOverride = {});
    bool ClaimMailAttachment(std::uint32_t mailId, RpgSystems* rpg = nullptr);
    bool DeleteMail(std::uint32_t mailId);
    [[nodiscard]] std::size_t UnreadMailCount() const noexcept;
    [[nodiscard]] const std::vector<MailMessage>& Inbox() const noexcept { return inbox_; }
    [[nodiscard]] const std::vector<MailMessage>& Outbox() const noexcept { return outbox_; }

    // Dungeon Gate & Timer (CNetMsgProcessor_Dungeon [19,x])
    void SpawnDungeonGate(std::uint16_t recIndex, std::uint32_t serial, bool open = true) noexcept;
    void DestroyDungeonGate(std::uint32_t serial) noexcept;
    void SetDungeonGateOpen(bool open) noexcept { dungeon_.gateOpen = open; }
    void EnterDungeon(std::uint8_t mapIndex, float durationSec = 0.0f, std::uint16_t missionTarget = 0) noexcept;
    void ExitDungeon() noexcept;
    void UpdateDungeonTimer(std::uint16_t leftTimeSec, std::uint16_t missionProgress) noexcept;
    void SetDungeonError(std::uint8_t errCode) noexcept { dungeon_.lastErrorCode = errCode; }
    void ApplyBattleDungeonEvent(const net::BattleDungeonEvent& ev);
    [[nodiscard]] const DungeonGateState& Dungeon() const noexcept { return dungeon_; }

    // Race Specials: MAU, Animus, Siege, Guard Towers, Mining
    void RegisterMauSlot(std::uint8_t slot, const MauUnitSlot& unit);
    bool MountMau(std::uint8_t slot);
    bool DismountMau() noexcept;
    bool FireMauWeapon(std::uint32_t ammoCost = 1);
    bool RepairMau(std::uint8_t slot);
    bool RefillMauAmmo(std::uint8_t slot, std::uint32_t mainAmmo, std::uint32_t subAmmo) noexcept;
    bool SetMauPart(std::uint8_t slot, std::uint8_t partIdx, std::uint16_t partCode,
                    std::uint32_t partDurability) noexcept;
    bool UpdateMauPartDurability(std::uint8_t slot, std::uint32_t partDurability, std::int8_t partIdx = -1) noexcept;
    bool UpdateMauGauge(std::uint8_t slot, std::uint32_t hpGauge) noexcept;
    bool ConsumeMauBooster(std::uint8_t slot, std::uint32_t fuelCost = 1) noexcept;
    bool DestroyMauSlot(std::uint8_t slot) noexcept;
    bool ReturnMauSlot(std::uint8_t slot) noexcept;
    void SetMauError(std::uint8_t errCode) noexcept { mau_.lastErrorCode = errCode; }
    [[nodiscard]] const MauControllerState& Mau() const noexcept { return mau_; }

    bool SummonAnimus(AnimusClass kind, std::uint32_t serial, std::uint8_t level = 1);
    void ReconcileAnimusSummon(std::uint8_t errCode, AnimusClass kind, std::uint32_t serial, std::uint32_t hp,
                               std::uint32_t maxHp, std::uint32_t fp, std::uint32_t maxFp, std::uint64_t exp,
                               std::uint8_t level);
    void ReconcileAnimusRecall(std::uint8_t errCode, std::uint8_t recallStatus = 0) noexcept;
    void SetAnimusHp(std::uint32_t hp) noexcept;
    void SetAnimusFp(std::uint32_t fp) noexcept;
    void UpdateAnimusExp(std::uint64_t exp, std::uint8_t newLevel = 0) noexcept;
    void RecallAnimus() noexcept { animus_.summoned = false; }
    void CommandAnimus(AnimusStance stance, std::uint32_t targetSerial = 0) noexcept;
    [[nodiscard]] const AnimusState& Animus() const noexcept { return animus_; }

    bool DeploySiegeKit(std::uint16_t kitItemIndex, std::uint32_t ammo = 100);
    void PackSiegeKit() noexcept;
    void ApplySiegeState(bool deployed, std::uint16_t kitItemIndex, std::uint32_t ownerSerial = 0,
                         std::uint8_t mode = 1, std::uint8_t errCode = 0) noexcept;
    void SetSiegeError(std::uint8_t errCode) noexcept { siege_.lastErrorCode = errCode; }
    [[nodiscard]] const SiegeKitState& Siege() const noexcept { return siege_; }

    // Transport Ship (CNetMsgProcessor_TransportShip [33,x])
    void UpdateTransportShipSchedule(std::uint8_t stateCode, bool arrived, std::uint8_t portIndex,
                                     std::uint32_t remainingSec) noexcept;
    void NotifyTransportShipDepart() noexcept;
    void NotifyTransportShipDock(std::uint8_t dockState) noexcept;
    void BoardTransportShip(bool consumeTicket = true) noexcept;
    void DisembarkTransportShip() noexcept;
    [[nodiscard]] const TransportShipState& TransportShip() const noexcept { return transportShip_; }

    bool DeployGuardTower() noexcept;
    void RecallGuardTower() noexcept;
    [[nodiscard]] std::uint32_t ActiveTowers() const noexcept { return activeTowers_; }

    bool StartMining(std::uint8_t mineArea, std::uint8_t oreType);
    void StopMining() noexcept { mining_.active = false; }
    void SetManualMiningDenied(bool denied) noexcept { mining_.manualStartDenied = denied; }
    bool StartAutoMining(std::uint32_t machineSerial, std::uint8_t mineArea, std::uint8_t oreType,
                         std::uint32_t batteryUnits) noexcept;
    void StopAutoMining() noexcept;
    void UpdateAutoMinerBattery(std::uint32_t batteryUnits, std::uint8_t selectedSlot = 0xFFu) noexcept;
    void RecordAutoMinedOre(std::uint16_t itemIndex);
    [[nodiscard]] const MiningState& Mining() const noexcept { return mining_; }

    // Chip War, HSK & Nuclear (CNetMsgProcessor_HSKQuest [25,x] & Nuclear [60,x])
    void StartChipWar(std::uint32_t durationSec = 3600);
    void SetChipWarPhase(ChipWarPhase phase, std::uint32_t remainingSec, std::int8_t winRace = -1,
                         bool lossCondition = false) noexcept;
    void SetAllChipHp(float bellatoPercent, float coraPercent, float accretiaPercent) noexcept;
    void SetChipWarChipHolder(std::uint8_t raceCode, std::uint32_t playerSerial, std::string_view playerName);
    void SetHolystoneKeeperState(std::uint8_t raceCode, float hpPercent, bool awake) noexcept;
    void SetMineControlRace(std::uint8_t raceCode) noexcept { chipWar_.mineControlRace = raceCode; }
    void DamageControlChip(std::uint8_t raceCode, float damagePercent);
    void TriggerNuclearMissile(std::uint8_t targetRace, bool active) noexcept;
    void ArmNuclearDrop(bool armed) noexcept { chipWar_.nuclearDropArmed = armed; }
    void BeginNuclearWarning(std::uint8_t raceCode, std::uint8_t missileIndex, const core::Vec3& targetPos,
                             float countdownSec = 9.0f);
    void LaunchNuclearMissile(std::uint8_t raceCode, std::uint8_t missileIndex, const core::Vec3& targetPos,
                              float countdownSec = 9.0f);
    void ImpactNuclearMissile(std::uint8_t raceCode, std::uint8_t missileIndex) noexcept;
    void CancelNuclearMissile(std::uint8_t raceCode, std::uint8_t missileIndex) noexcept;
    void ClearNuclearState() noexcept;
    void ApplyNuclearEvent(const net::NuclearEvent& ev);
    void ApplyChipWarEvent(const net::ChipWarStateEvent& ev);
    void ApplyHskWarEvent(const net::HskWarEvent& ev);
    void ApplyCashShopEvent(const net::CashShopEvent& ev, RpgSystems* rpg = nullptr);
    [[nodiscard]] const ChipWarState& ChipWar() const noexcept { return chipWar_; }
    [[nodiscard]] const CashShopState& CashShop() const noexcept { return cashShop_; }

    void Step(float dtSeconds);

private:
    std::vector<PartyMemberState> party_;
    PendingPartyInvite pendingPartyInvite_{};
    std::vector<PendingPartyInvite> partyApplicants_;
    PartyLootRule partyLootRule_ = PartyLootRule::RoundRobin;
    bool partyLocked_ = false;
    std::uint8_t lastPartyError_ = 0;
    GuildState guild_{};
    PatriarchState patriarch_{};
    std::vector<std::string> friends_;
    std::vector<BuddyEntry> buddies_;
    PendingBuddyRequest pendingBuddyRequest_{};
    std::vector<MailMessage> inbox_;
    std::vector<MailMessage> outbox_;
    std::uint32_t nextMailId_ = 1;
    DungeonGateState dungeon_{};

    MauControllerState mau_{};
    AnimusState animus_{};
    SiegeKitState siege_{};
    TransportShipState transportShip_{};
    std::uint32_t activeTowers_ = 0;
    MiningState mining_{};
    ChipWarState chipWar_{};
    CashShopState cashShop_{};
};
} // namespace synaptix::world
