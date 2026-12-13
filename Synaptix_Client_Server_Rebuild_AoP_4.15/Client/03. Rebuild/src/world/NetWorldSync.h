#pragma once

#include "core/MathTypes.h"
#include "data/MapTable.h"
#include "net/ZoneSession.h"
#include "world/BspCollision.h"
#include "world/CombatSystem.h"
#include "world/EndgameSystems.h"
#include "world/EntityStore.h"
#include "world/RpgSystems.h"
#include "world/SynaptixMods.h"
#include "world/SpatialGrid.h"
#include "world/WorldWave4Systems.h"
#include "world/WorldWave5Parity.h"
#include "world/WorldWave6Systems.h"
#include "world/WorldWave7Systems.h"

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace synaptix::world
{
struct GroundItemBox
{
    std::uint16_t netIndex = 0;
    std::uint32_t serial = 0;
    std::uint8_t tableCode = 0;
    std::uint16_t itemIndex = 0;
    core::Vec3 position{};
    std::uint32_t ownerSerial = 0;
};

// Consumes typed network events from `net::ZoneSession` and updates `EntityStore`, `SpatialGrid`,
// local player vitals/position, and server `[4,3]` move-error reconciliation with optional `BspCollision`.
class NetWorldSync
{
public:
    NetWorldSync(EntityStore& store, SpatialGrid& grid, const BspCollision* collision = nullptr) noexcept;

    void SetCollision(const BspCollision* collision) noexcept { collision_ = collision; }
    void SetCombatSystem(CombatSystem* combat) noexcept { combat_ = combat; }
    void SetRpgSystems(RpgSystems* rpg) noexcept { rpg_ = rpg; }
    void SetEndgameSystems(EndgameSystems* endgame) noexcept { endgame_ = endgame; }
    void SetSynaptixMods(SynaptixMods* mods) noexcept { mods_ = mods; }
    void ApplyEvents(std::span<const net::ZoneEvent> events);
    void ApplyEvent(const net::ZoneEvent& ev);

    // Moves local player toward `target` using `BspCollision::SlideMove` (when attached) and mirrors into EntityStore.
    core::Vec3 StepLocalMove(const core::Vec3& target);
    void StepSimulation(float dtSeconds);
    void RebuildSpatialGrid();

    [[nodiscard]] EntityId LocalEntityId() const noexcept { return localEntityId_; }
    [[nodiscard]] std::uint32_t LocalSerial() const noexcept { return localSerial_; }
    [[nodiscard]] std::uint16_t MapIndex() const noexcept { return mapIndex_; }
    [[nodiscard]] const core::Vec3& LocalPosition() const noexcept { return localPosition_; }
    [[nodiscard]] std::uint32_t Hp() const noexcept { return hp_; }
    [[nodiscard]] std::uint32_t MaxHp() const noexcept { return maxHp_; }
    [[nodiscard]] std::uint32_t Sp() const noexcept { return sp_; }
    [[nodiscard]] std::uint32_t MaxSp() const noexcept { return maxSp_; }
    [[nodiscard]] std::uint32_t Fp() const noexcept { return fp_; }
    [[nodiscard]] std::uint32_t MaxFp() const noexcept { return maxFp_; }
    [[nodiscard]] std::uint32_t Dp() const noexcept { return dp_; }
    [[nodiscard]] std::uint32_t MaxDp() const noexcept { return maxDp_; }
    [[nodiscard]] std::uint32_t MoveErrorCount() const noexcept { return moveErrorCount_; }
    [[nodiscard]] std::uint8_t LastMoveErrorCode() const noexcept { return lastMoveErrorCode_; }
    [[nodiscard]] std::uint32_t MapTransitionCount() const noexcept { return mapTransitionCount_; }
    [[nodiscard]] std::uint8_t Level() const noexcept { return localLevel_; }
    [[nodiscard]] std::uint64_t Exp() const noexcept { return localExp_; }

    [[nodiscard]] const std::vector<GroundItemBox>& GroundItemBoxes() const noexcept { return groundItemBoxes_; }
    [[nodiscard]] std::optional<GroundItemBox> FindNearestLootableBox(const core::Vec3& pos,
                                                                      float maxDist) const noexcept;
    void SetActorMaxHp(std::uint32_t serial, std::uint32_t maxHp);
    [[nodiscard]] float GetActorHpRatio(std::uint32_t serial) const noexcept;
    [[nodiscard]] std::uint32_t FindNearestNpcSerial(const core::Vec3& pos, float maxDist) const noexcept;
    [[nodiscard]] std::optional<data::MapPortalInfo> FindNearestPortal(const data::MapTable& maps,
                                                                       const core::Vec3& pos,
                                                                       float maxDist) const noexcept;

    // Wave-1 authoritative reconciliation entry points (Buddy, Mail, Mastery/SF PT, Guild, Dungeon)
    void ReconcileBuddyEntry(const BuddyEntry& buddy);
    void ReconcileBuddyOnline(std::uint32_t serial, bool online, std::uint8_t mapIndex = 0xFFu,
                              std::uint8_t zoneIndex = 0xFFu);
    void ReconcileBuddyRequest(std::uint16_t requesterIndex, std::uint32_t requesterSerial,
                               std::string_view requesterName);
    void ReconcileMailHeader(const MailMessage& mail);
    bool ReconcileMailClaim(std::uint32_t mailId);
    void ReconcileMasteryPt(MasterySlot slot, std::uint32_t pt);
    void ReconcileSkillPt(std::uint8_t skillSlot, std::uint32_t pt);
    void ReconcileForceMasteryPt(std::uint8_t forceMasteryIdx, std::uint32_t pt);
    void ReconcileGuildDownload(std::uint32_t guildSerial, std::string_view name, std::uint8_t grade,
                                std::uint32_t emblemCode, std::uint64_t guildDalant, std::uint64_t guildGold,
                                std::uint32_t guildPoints, std::vector<GuildMemberEntry> members);
    void ReconcileGuildMemberRank(std::uint32_t memberSerial, std::uint8_t newRank);
    void ReconcileGuildAlliances(std::vector<GuildAllianceEntry> alliances);
    void ReconcileDungeonGate(bool spawned, std::uint16_t recIndex, std::uint32_t serial, bool open);
    void ReconcileDungeonState(bool entered, std::uint8_t mapIndex, std::uint16_t leftTimeSec,
                               std::uint16_t missionProgress);

    // Wave-2 authoritative reconciliation entry points (Siege, Animus, MAU, TransportShip, Patriarch/Vote, Nuclear)
    void ReconcileSiegeState(bool deployed, std::uint16_t kitItemIndex, std::uint32_t ownerSerial = 0,
                             std::uint8_t mode = 1, std::uint8_t errCode = 0);
    void ReconcileAnimusSummon(std::uint8_t errCode, AnimusClass kind, std::uint32_t serial, std::uint32_t hp,
                               std::uint32_t maxHp, std::uint32_t fp, std::uint32_t maxFp, std::uint64_t exp,
                               std::uint8_t level);
    void ReconcileAnimusRecall(std::uint8_t errCode, std::uint8_t recallStatus = 0);
    void ReconcileAnimusHp(std::uint32_t hp);
    void ReconcileAnimusFp(std::uint32_t fp);
    void ReconcileAnimusExp(std::uint64_t exp, std::uint8_t newLevel = 0);
    void ReconcileMauTake(std::uint8_t errCode, std::uint8_t slot);
    void ReconcileMauLeave(std::uint8_t errCode);
    void ReconcileMauRepair(std::uint8_t errCode, std::uint8_t slot);
    void ReconcileMauAmmo(std::uint8_t errCode, std::uint8_t slot, std::uint32_t mainAmmo, std::uint32_t subAmmo);
    void ReconcileMauGauge(std::uint8_t slot, std::uint32_t hpGauge);
    void ReconcileMauPartDurability(std::uint8_t slot, std::uint32_t partDurability, std::int8_t partIdx = -1);
    void ReconcileMauDestroy(std::uint8_t slot);
    void ReconcileTransportShipSchedule(std::uint8_t stateCode, bool arrived, std::uint8_t portIndex,
                                        std::uint32_t remainingSec);
    void ReconcileTransportShipDepart();
    void ReconcileTransportShipDock(std::uint8_t dockState);
    void ReconcileTransportShipBoard(bool consumeTicket = true);
    void ReconcilePatriarchTaxRate(std::uint8_t taxPercent);
    void ReconcilePatriarchEvent(const net::PatriarchEvent& ev);
    void ReconcileVoteEvent(const net::VoteEvent& ev);
    void ReconcileNuclearEvent(const net::NuclearEvent& ev);

    [[nodiscard]] std::uint8_t LastNotifyAction() const noexcept { return lastNotifyAction_; }
    [[nodiscard]] std::uint8_t LastNotifyCode() const noexcept { return lastNotifyCode_; }
    [[nodiscard]] std::int16_t BillingType() const noexcept { return billingType_; }
    [[nodiscard]] std::int32_t BillingRemainSeconds() const noexcept { return billingRemainSec_; }
    [[nodiscard]] std::uint16_t LastBindRecIndex() const noexcept { return lastBindRecIndex_; }
    [[nodiscard]] const std::string& LastExtendedChatText() const noexcept { return lastExtendedChatText_; }
    [[nodiscard]] WorldWave4Systems& Wave4() noexcept { return wave4_; }
    [[nodiscard]] const WorldWave4Systems& Wave4() const noexcept { return wave4_; }
    [[nodiscard]] WorldWave5Parity& Wave5() noexcept { return wave5_; }
    [[nodiscard]] const WorldWave5Parity& Wave5() const noexcept { return wave5_; }
    [[nodiscard]] WorldWave6Systems& Wave6() noexcept { return wave6_; }
    [[nodiscard]] const WorldWave6Systems& Wave6() const noexcept { return wave6_; }
    [[nodiscard]] WorldWave7Systems& Wave7() noexcept { return wave7_; }
    [[nodiscard]] const WorldWave7Systems& Wave7() const noexcept { return wave7_; }

private:
    struct ActorHpState
    {
        std::uint32_t hp = 1000;
        std::uint32_t maxHp = 1000;
        bool dead = false;
        bool hitSeen = false;
    };

    static EntityKind MapActorKind(net::ActorKind kind) noexcept;
    [[nodiscard]] core::Vec3 SnapToFloor(const core::Vec3& pos) const noexcept;
    void UpsertRemoteActor(const net::ActorMoveEvent& move);
    void UpdateEntityPosition(EntityId id, const core::Vec3& pos, float targetX, float targetZ, bool moving) noexcept;
    void ApplyDamageToActorHp(std::uint32_t serial, std::uint32_t damage);
    void RemoveGroundItemBox(std::uint32_t serial);
    void ApplyWave3Event(const net::ZoneEvent& ev);
    void ApplyWave4Event(const net::ZoneEvent& ev);

    EntityStore& store_;
    SpatialGrid& grid_;
    const BspCollision* collision_ = nullptr;
    CombatSystem* combat_ = nullptr;
    RpgSystems* rpg_ = nullptr;
    EndgameSystems* endgame_ = nullptr;
    SynaptixMods* mods_ = nullptr;

    EntityId localEntityId_{};
    std::uint32_t localSerial_ = 0;
    std::uint16_t mapIndex_ = 0;
    core::Vec3 localPosition_{};
    std::uint32_t hp_ = 0;
    std::uint32_t maxHp_ = 0;
    std::uint32_t sp_ = 0;
    std::uint32_t maxSp_ = 0;
    std::uint32_t fp_ = 0;
    std::uint32_t maxFp_ = 0;
    std::uint32_t dp_ = 0;
    std::uint32_t maxDp_ = 0;
    std::uint32_t moveErrorCount_ = 0;
    std::uint8_t lastMoveErrorCode_ = 0;
    std::uint32_t mapTransitionCount_ = 0;
    std::uint8_t localLevel_ = 1;
    std::uint64_t localExp_ = 0;
    std::vector<GroundItemBox> groundItemBoxes_;
    std::unordered_map<std::uint32_t, ActorHpState> actorHpBySerial_;
    std::uint8_t lastNotifyAction_ = 0;
    std::uint8_t lastNotifyCode_ = 0;
    std::int16_t billingType_ = 0;
    std::int32_t billingRemainSec_ = 0;
    std::uint16_t lastBindRecIndex_ = 0;
    std::string lastExtendedChatText_;
    WorldWave4Systems wave4_{};
    WorldWave5Parity wave5_{};
    WorldWave6Systems wave6_{};
    WorldWave7Systems wave7_{};
};
} // namespace synaptix::world
