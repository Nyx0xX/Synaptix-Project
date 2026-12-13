#include "world/NetWorldSync.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synaptix::world
{
core::Vec3 NetWorldSync::StepLocalMove(const core::Vec3& target)
{
    core::Vec3 resolved = target;
    if (collision_ != nullptr)
    {
        resolved = collision_->SlideMove(localPosition_, target);
    }
    localPosition_ = resolved;
    if (localEntityId_.IsValid())
    {
        UpdateEntityPosition(localEntityId_, localPosition_, target.x, target.z, true);
    }
    return localPosition_;
}

void NetWorldSync::StepSimulation(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }
    wave4_.Step(dtSeconds);
    wave5_.Step(dtSeconds);
    wave7_.Step(dtSeconds);
    EntityColumns cols = store_.Columns();
    const std::uint32_t count = store_.Count();
    for (std::uint32_t i = 0; i < count; ++i)
    {
        cols.animTime[i] += dtSeconds;
        if ((cols.flags[i] & EntityFlag::Corpse) != 0)
        {
            continue;
        }
        if ((cols.flags[i] & EntityFlag::Moving) != 0)
        {
            const float dx = cols.targetX[i] - cols.x[i];
            const float dz = cols.targetZ[i] - cols.z[i];
            const float distSq = dx * dx + dz * dz;
            if (distSq > 0.25f)
            {
                const float dist = std::sqrt(distSq);
                const float speed = (cols.moveSpeed[i] > 1.0f) ? cols.moveSpeed[i] : 55.0f;
                const float step = std::min(dist, speed * dtSeconds);
                cols.x[i] += (dx / dist) * step;
                cols.z[i] += (dz / dist) * step;
                cols.yaw[i] = std::atan2(dx, dz);
                if (cols.animState[i] != 2u)
                {
                    cols.animState[i] = 1u;
                }
            }
            else
            {
                cols.x[i] = cols.targetX[i];
                cols.z[i] = cols.targetZ[i];
                cols.flags[i] &= ~EntityFlag::Moving;
                if (cols.animState[i] == 1u)
                {
                    cols.animState[i] = 0u;
                }
            }
        }
    }
}

void NetWorldSync::RebuildSpatialGrid()
{
    const ConstEntityColumns cols = store_.ConstColumns();
    grid_.Rebuild(cols.x, cols.z);
}

void NetWorldSync::RemoveGroundItemBox(std::uint32_t serial)
{
    groundItemBoxes_.erase(
        std::remove_if(groundItemBoxes_.begin(), groundItemBoxes_.end(),
                       [serial](const GroundItemBox& box) { return box.serial == serial; }),
        groundItemBoxes_.end());
    EntityId id = store_.FindBySerial(EntityKind::ItemBox, serial);
    if (id.IsValid())
    {
        store_.Destroy(id);
    }
}

void NetWorldSync::ApplyDamageToActorHp(std::uint32_t serial, std::uint32_t damage)
{
    if (serial == 0 || damage == 0)
    {
        return;
    }
    if (localSerial_ != 0 && serial == localSerial_)
    {
        return;
    }
    ActorHpState& st = actorHpBySerial_[serial];
    if (st.dead)
    {
        return;
    }
    if (!st.hitSeen && damage >= st.maxHp)
    {
        st.maxHp = std::max<std::uint32_t>(1000u, damage * 2u);
        st.hp = st.maxHp;
    }
    st.hitSeen = true;
    st.hp = (st.hp > damage) ? (st.hp - damage) : 0u;
    wave5_.TriggerHitFlash(serial);
}

void NetWorldSync::SetActorMaxHp(std::uint32_t serial, std::uint32_t maxHp)
{
    if (serial == 0 || maxHp == 0)
    {
        return;
    }
    ActorHpState& st = actorHpBySerial_[serial];
    st.maxHp = maxHp;
    st.hp = std::min(st.hp, maxHp);
    if (!st.hitSeen && !st.dead)
    {
        st.hp = maxHp;
    }
}

float NetWorldSync::GetActorHpRatio(std::uint32_t serial) const noexcept
{
    if (serial == 0)
    {
        return 0.0f;
    }
    if (localSerial_ != 0 && serial == localSerial_ && maxHp_ > 0)
    {
        return std::clamp(static_cast<float>(hp_) / static_cast<float>(maxHp_), 0.0f, 1.0f);
    }
    if (const auto it = actorHpBySerial_.find(serial); it != actorHpBySerial_.end())
    {
        if (it->second.dead || it->second.maxHp == 0)
        {
            return 0.0f;
        }
        return std::clamp(static_cast<float>(it->second.hp) / static_cast<float>(it->second.maxHp), 0.0f, 1.0f);
    }
    EntityId id = store_.FindBySerial(EntityKind::Player, serial);
    if (!id.IsValid())
    {
        id = store_.FindBySerial(EntityKind::Monster, serial);
    }
    if (id.IsValid())
    {
        const std::uint32_t dense = store_.DenseIndexOf(id);
        if (dense < store_.Count() && (store_.ConstColumns().flags[dense] & EntityFlag::Corpse) != 0)
        {
            return 0.0f;
        }
    }
    return 1.0f;
}

std::optional<GroundItemBox> NetWorldSync::FindNearestLootableBox(const core::Vec3& pos, float maxDist) const noexcept
{
    if (maxDist < 0.0f || groundItemBoxes_.empty())
    {
        return std::nullopt;
    }
    const float maxDistSq = maxDist * maxDist;
    std::optional<GroundItemBox> best;
    float bestDistSq = std::numeric_limits<float>::max();
    for (const GroundItemBox& box : groundItemBoxes_)
    {
        const float dx = box.position.x - pos.x;
        const float dz = box.position.z - pos.z;
        const float dSq = dx * dx + dz * dz;
        if (dSq <= maxDistSq && dSq < bestDistSq)
        {
            bestDistSq = dSq;
            best = box;
        }
    }
    return best;
}

std::uint32_t NetWorldSync::FindNearestNpcSerial(const core::Vec3& pos, float maxDist) const noexcept
{
    if (maxDist < 0.0f)
    {
        return 0;
    }
    const ConstEntityColumns cols = store_.ConstColumns();
    const std::uint32_t count = store_.Count();
    std::uint32_t bestSerial = 0;
    float bestDistSq = maxDist * maxDist;
    grid_.ForEachInRadius(pos.x, pos.z, maxDist,
                          [&](std::uint32_t dense)
                          {
                              if (dense >= count)
                              {
                                  return;
                              }
                              if (cols.kind[dense] != EntityKind::Npc ||
                                  (cols.flags[dense] & EntityFlag::Alive) == 0 ||
                                  (cols.flags[dense] & EntityFlag::Corpse) != 0)
                              {
                                  return;
                              }
                              const float dx = cols.x[dense] - pos.x;
                              const float dz = cols.z[dense] - pos.z;
                              const float dSq = dx * dx + dz * dz;
                              if (dSq <= bestDistSq)
                              {
                                  bestDistSq = dSq;
                                  bestSerial = cols.netSerial[dense];
                              }
                          });
    return bestSerial;
}

std::optional<data::MapPortalInfo> NetWorldSync::FindNearestPortal(const data::MapTable& maps, const core::Vec3& pos,
                                                                   float maxDist) const noexcept
{
    if (maxDist < 0.0f || mapIndex_ >= maps.MapCount())
    {
        return std::nullopt;
    }
    const data::MapEntry& map = maps.Map(mapIndex_);
    const float maxDistSq = maxDist * maxDist;
    float bestDistSq = std::numeric_limits<float>::max();
    std::optional<data::MapPortalInfo> best;
    for (std::size_t p = 0; p < map.portals.size(); ++p)
    {
        const data::MapPortalInfo info = maps.DecodePortal(mapIndex_, p);
        if (!info.valid || !info.usable)
        {
            continue;
        }
        const float dx = info.position[0] - pos.x;
        const float dz = info.position[2] - pos.z;
        const float dSq = dx * dx + dz * dz;
        if (dSq <= maxDistSq && dSq < bestDistSq)
        {
            bestDistSq = dSq;
            best = info;
        }
    }
    return best;
}

void NetWorldSync::ReconcileBuddyEntry(const BuddyEntry& buddy)
{
    if (endgame_ != nullptr)
    {
        (void)endgame_->AddOrUpdateBuddy(buddy);
    }
}

void NetWorldSync::ReconcileBuddyOnline(std::uint32_t serial, bool online, std::uint8_t mapIndex, std::uint8_t zoneIndex)
{
    if (endgame_ != nullptr)
    {
        (void)endgame_->SetBuddyOnline(serial, online, mapIndex, zoneIndex);
    }
}

void NetWorldSync::ReconcileBuddyRequest(std::uint16_t requesterIndex, std::uint32_t requesterSerial,
                                         std::string_view requesterName)
{
    if (endgame_ != nullptr)
    {
        endgame_->RecordPendingBuddyRequest(requesterIndex, requesterSerial, requesterName);
    }
}

void NetWorldSync::ReconcileMailHeader(const MailMessage& mail)
{
    if (endgame_ != nullptr)
    {
        endgame_->ReceiveMail(mail);
    }
}

bool NetWorldSync::ReconcileMailClaim(std::uint32_t mailId)
{
    return (endgame_ != nullptr) && endgame_->ClaimMailAttachment(mailId, rpg_);
}

void NetWorldSync::ReconcileMasteryPt(MasterySlot slot, std::uint32_t pt)
{
    if (rpg_ != nullptr)
    {
        rpg_->SetMasteryPt(slot, pt);
    }
}

void NetWorldSync::ReconcileSkillPt(std::uint8_t skillSlot, std::uint32_t pt)
{
    if (rpg_ != nullptr)
    {
        rpg_->SetSkillPt(skillSlot, pt, true);
    }
}

void NetWorldSync::ReconcileForceMasteryPt(std::uint8_t forceMasteryIdx, std::uint32_t pt)
{
    if (rpg_ != nullptr)
    {
        rpg_->SetForceMasteryPt(forceMasteryIdx, pt, true);
    }
}

void NetWorldSync::ReconcileGuildDownload(std::uint32_t guildSerial, std::string_view name, std::uint8_t grade,
                                          std::uint32_t emblemCode, std::uint64_t guildDalant,
                                          std::uint64_t guildGold, std::uint32_t guildPoints,
                                          std::vector<GuildMemberEntry> members)
{
    if (endgame_ != nullptr)
    {
        endgame_->ApplyGuildDownload(guildSerial, name, grade, emblemCode, guildDalant, guildGold, guildPoints,
                                     std::move(members));
    }
}

void NetWorldSync::ReconcileGuildMemberRank(std::uint32_t memberSerial, std::uint8_t newRank)
{
    if (endgame_ != nullptr)
    {
        (void)endgame_->SetGuildMemberRank(memberSerial, newRank);
    }
}

void NetWorldSync::ReconcileGuildAlliances(std::vector<GuildAllianceEntry> alliances)
{
    if (endgame_ != nullptr)
    {
        endgame_->SetGuildAlliances(std::move(alliances));
    }
}

void NetWorldSync::ReconcileDungeonGate(bool spawned, std::uint16_t recIndex, std::uint32_t serial, bool open)
{
    if (endgame_ == nullptr)
    {
        return;
    }
    if (spawned)
    {
        endgame_->SpawnDungeonGate(recIndex, serial, open);
    }
    else
    {
        endgame_->DestroyDungeonGate(serial);
    }
}

void NetWorldSync::ReconcileDungeonState(bool entered, std::uint8_t mapIndex, std::uint16_t leftTimeSec,
                                         std::uint16_t missionProgress)
{
    if (endgame_ == nullptr)
    {
        return;
    }
    if (entered)
    {
        if (!endgame_->Dungeon().inDungeon || endgame_->Dungeon().mapIndex != mapIndex)
        {
            endgame_->EnterDungeon(mapIndex, static_cast<float>(leftTimeSec));
        }
        endgame_->UpdateDungeonTimer(leftTimeSec, missionProgress);
    }
    else
    {
        endgame_->ExitDungeon();
    }
}

void NetWorldSync::ReconcileSiegeState(bool deployed, std::uint16_t kitItemIndex, std::uint32_t ownerSerial,
                                       std::uint8_t mode, std::uint8_t errCode)
{
    if (endgame_ != nullptr)
    {
        endgame_->ApplySiegeState(deployed, kitItemIndex, ownerSerial, mode, errCode);
    }
}

void NetWorldSync::ReconcileAnimusSummon(std::uint8_t errCode, AnimusClass kind, std::uint32_t serial,
                                         std::uint32_t hp, std::uint32_t maxHp, std::uint32_t fp, std::uint32_t maxFp,
                                         std::uint64_t exp, std::uint8_t level)
{
    if (endgame_ != nullptr)
    {
        endgame_->ReconcileAnimusSummon(errCode, kind, serial, hp, maxHp, fp, maxFp, exp, level);
    }
}

void NetWorldSync::ReconcileAnimusRecall(std::uint8_t errCode, std::uint8_t recallStatus)
{
    if (endgame_ != nullptr)
    {
        endgame_->ReconcileAnimusRecall(errCode, recallStatus);
    }
}

void NetWorldSync::ReconcileAnimusHp(std::uint32_t hp)
{
    if (endgame_ != nullptr)
    {
        endgame_->SetAnimusHp(hp);
    }
}

void NetWorldSync::ReconcileAnimusFp(std::uint32_t fp)
{
    if (endgame_ != nullptr)
    {
        endgame_->SetAnimusFp(fp);
    }
}

void NetWorldSync::ReconcileAnimusExp(std::uint64_t exp, std::uint8_t newLevel)
{
    if (endgame_ != nullptr)
    {
        endgame_->UpdateAnimusExp(exp, newLevel);
    }
}

void NetWorldSync::ReconcileMauTake(std::uint8_t errCode, std::uint8_t slot)
{
    if (endgame_ == nullptr)
    {
        return;
    }
    if (errCode != 0)
    {
        endgame_->SetMauError(errCode);
        return;
    }
    (void)endgame_->MountMau(slot);
}

void NetWorldSync::ReconcileMauLeave(std::uint8_t errCode)
{
    if (endgame_ == nullptr)
    {
        return;
    }
    if (errCode != 0)
    {
        endgame_->SetMauError(errCode);
        return;
    }
    (void)endgame_->DismountMau();
}

void NetWorldSync::ReconcileMauRepair(std::uint8_t errCode, std::uint8_t slot)
{
    if (endgame_ == nullptr)
    {
        return;
    }
    if (errCode != 0)
    {
        endgame_->SetMauError(errCode);
        return;
    }
    (void)endgame_->RepairMau(slot);
}

void NetWorldSync::ReconcileMauAmmo(std::uint8_t errCode, std::uint8_t slot, std::uint32_t mainAmmo,
                                    std::uint32_t subAmmo)
{
    if (endgame_ == nullptr)
    {
        return;
    }
    if (errCode != 0)
    {
        endgame_->SetMauError(errCode);
        return;
    }
    (void)endgame_->RefillMauAmmo(slot, mainAmmo, subAmmo);
}

void NetWorldSync::ReconcileMauGauge(std::uint8_t slot, std::uint32_t hpGauge)
{
    if (endgame_ != nullptr)
    {
        (void)endgame_->UpdateMauGauge(slot, hpGauge);
    }
}

void NetWorldSync::ReconcileMauPartDurability(std::uint8_t slot, std::uint32_t partDurability, std::int8_t partIdx)
{
    if (endgame_ != nullptr)
    {
        (void)endgame_->UpdateMauPartDurability(slot, partDurability, partIdx);
    }
}

void NetWorldSync::ReconcileMauDestroy(std::uint8_t slot)
{
    if (endgame_ != nullptr)
    {
        (void)endgame_->DestroyMauSlot(slot);
    }
}

void NetWorldSync::ReconcileTransportShipSchedule(std::uint8_t stateCode, bool arrived, std::uint8_t portIndex,
                                                  std::uint32_t remainingSec)
{
    if (endgame_ != nullptr)
    {
        endgame_->UpdateTransportShipSchedule(stateCode, arrived, portIndex, remainingSec);
    }
}

void NetWorldSync::ReconcileTransportShipDepart()
{
    if (endgame_ != nullptr)
    {
        endgame_->NotifyTransportShipDepart();
    }
}

void NetWorldSync::ReconcileTransportShipDock(std::uint8_t dockState)
{
    if (endgame_ != nullptr)
    {
        endgame_->NotifyTransportShipDock(dockState);
    }
}

void NetWorldSync::ReconcileTransportShipBoard(bool consumeTicket)
{
    if (endgame_ != nullptr)
    {
        endgame_->BoardTransportShip(consumeTicket);
    }
}

void NetWorldSync::ReconcilePatriarchTaxRate(std::uint8_t taxPercent)
{
    if (endgame_ != nullptr)
    {
        endgame_->SetPatriarchTaxRate(taxPercent);
    }
}

void NetWorldSync::ReconcilePatriarchEvent(const net::PatriarchEvent& ev)
{
    if (endgame_ != nullptr)
    {
        endgame_->ApplyPatriarchEvent(ev);
    }
}

void NetWorldSync::ReconcileVoteEvent(const net::VoteEvent& ev)
{
    if (endgame_ != nullptr)
    {
        endgame_->ApplyVoteEvent(ev);
    }
}

void NetWorldSync::ReconcileNuclearEvent(const net::NuclearEvent& ev)
{
    if (endgame_ != nullptr)
    {
        endgame_->ApplyNuclearEvent(ev);
    }
}
} // namespace synaptix::world
