#include "world/NetWorldSync.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <variant>

namespace synaptix::world
{
NetWorldSync::NetWorldSync(EntityStore& store, SpatialGrid& grid, const BspCollision* collision) noexcept
    : store_(store), grid_(grid), collision_(collision)
{
}

EntityKind NetWorldSync::MapActorKind(net::ActorKind kind) noexcept
{
    switch (kind)
    {
    case net::ActorKind::Player:
        return EntityKind::Player;
    case net::ActorKind::Monster:
        return EntityKind::Monster;
    case net::ActorKind::Animus:
        return EntityKind::Animus;
    case net::ActorKind::GuardTower:
        return EntityKind::GuardTower;
    case net::ActorKind::ItemBox:
        return EntityKind::ItemBox;
    case net::ActorKind::ParkingUnit:
        return EntityKind::ParkingUnit;
    case net::ActorKind::Trap:
        return EntityKind::Trap;
    }
    return EntityKind::Monster;
}

core::Vec3 NetWorldSync::SnapToFloor(const core::Vec3& pos) const noexcept
{
    core::Vec3 snapped = pos;
    if (collision_ != nullptr)
    {
        const float floorY = collision_->GetFirstYpos(pos, true);
        if (floorY != kNoFloorSentinel)
        {
            snapped.y = floorY;
        }
    }
    return snapped;
}

void NetWorldSync::UpdateEntityPosition(EntityId id, const core::Vec3& pos, float targetX, float targetZ,
                                        bool moving) noexcept
{
    const std::uint32_t dense = store_.DenseIndexOf(id);
    if (dense >= store_.Count())
    {
        return;
    }
    EntityColumns cols = store_.Columns();
    cols.x[dense] = pos.x;
    cols.y[dense] = pos.y;
    cols.z[dense] = pos.z;
    cols.targetX[dense] = targetX;
    cols.targetZ[dense] = targetZ;
    if (moving)
    {
        cols.flags[dense] |= EntityFlag::Moving;
    }
    else
    {
        cols.flags[dense] &= ~EntityFlag::Moving;
    }
}

void NetWorldSync::UpsertRemoteActor(const net::ActorMoveEvent& move)
{
    const EntityKind kind = MapActorKind(move.kind);
    const core::Vec3 pos = SnapToFloor(move.cur);
    const float tarX = move.hasTarget ? move.targetX : pos.x;
    const float tarZ = move.hasTarget ? move.targetZ : pos.z;

    EntityId id = store_.FindBySerial(kind, move.serial);
    if (!id.IsValid())
    {
        if (move.serial != 0)
        {
            actorHpBySerial_.erase(move.serial);
        }
        SpawnDesc desc;
        desc.kind = kind;
        desc.netIndex = move.netIndex;
        desc.netSerial = move.serial;
        desc.position = pos;
        desc.moveSpeed = static_cast<float>(move.addSpeed);
        desc.flags = EntityFlag::Alive | (move.hasTarget ? EntityFlag::Moving : 0u);
        desc.modelRecIndex = move.recIndex;
        id = store_.Spawn(desc);
    }
    if (id.IsValid())
    {
        UpdateEntityPosition(id, pos, tarX, tarZ, move.hasTarget);
        const std::uint32_t dense = store_.DenseIndexOf(id);
        if (dense < store_.Count())
        {
            EntityColumns cols = store_.Columns();
            if (move.netIndex != 0)
            {
                cols.netIndex[dense] = move.netIndex;
            }
            if (move.recIndex != 0)
            {
                cols.modelRecIndex[dense] = move.recIndex;
            }
            if (move.kind == net::ActorKind::Player)
            {
                cols.raceCode[dense] = move.raceCode;
            }
            cols.animState[dense] = move.hasTarget ? 1u : 0u;
        }
    }
}

void NetWorldSync::ApplyEvents(std::span<const net::ZoneEvent> events)
{
    for (const net::ZoneEvent& ev : events)
    {
        ApplyEvent(ev);
    }
}

void NetWorldSync::ApplyEvent(const net::ZoneEvent& ev)
{
    std::visit(
        [this, &ev](const auto& payload)
        {
            using T = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<T, net::ZoneConnectedEvent>)
            {
                localSerial_ = payload.worldSerial;
                if (combat_ != nullptr)
                {
                    combat_->SetLocalSerial(localSerial_);
                }
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyBaseDownload(payload.base);
                }
                mapIndex_ = payload.base.mapIndex;
                hp_ = payload.base.hp;
                maxHp_ = payload.base.maxHp;
                sp_ = payload.base.sp;
                maxSp_ = payload.base.maxSp;
                fp_ = payload.base.fp;
                maxFp_ = payload.base.maxFp;
                dp_ = payload.base.dp;
                maxDp_ = payload.base.maxDp;
                localPosition_ = SnapToFloor(payload.base.position);

                EntityId existing = store_.FindBySerial(EntityKind::Player, localSerial_);
                if (!existing.IsValid())
                {
                    SpawnDesc desc;
                    desc.kind = EntityKind::Player;
                    desc.netIndex = payload.base.zoneIndex;
                    desc.netSerial = localSerial_;
                    desc.position = localPosition_;
                    desc.flags = EntityFlag::Alive | EntityFlag::LocalAvatar;
                    existing = store_.Spawn(desc);
                }
                localEntityId_ = existing;
                if (localEntityId_.IsValid())
                {
                    UpdateEntityPosition(localEntityId_, localPosition_, localPosition_.x, localPosition_.z, false);
                }
            }
            else if constexpr (std::is_same_v<T, net::MapChangedEvent>)
            {
                store_.Clear();
                grid_.Rebuild({}, {});
                groundItemBoxes_.clear();
                actorHpBySerial_.clear();
                mapIndex_ = payload.newMapIndex;
                localPosition_ = SnapToFloor(payload.position);
                ++mapTransitionCount_;

                SpawnDesc desc;
                desc.kind = EntityKind::Player;
                desc.netSerial = localSerial_;
                desc.position = localPosition_;
                desc.flags = EntityFlag::Alive | EntityFlag::LocalAvatar;
                localEntityId_ = store_.Spawn(desc);
                if (localEntityId_.IsValid())
                {
                    UpdateEntityPosition(localEntityId_, localPosition_, localPosition_.x, localPosition_.z, false);
                }
            }
            else if constexpr (std::is_same_v<T, net::ActorMoveEvent>)
            {
                if (payload.kind == net::ActorKind::Player && localSerial_ != 0 && payload.serial == localSerial_)
                {
                    localPosition_ = SnapToFloor(payload.cur);
                    if (localEntityId_.IsValid())
                    {
                        const float tarX = payload.hasTarget ? payload.targetX : localPosition_.x;
                        const float tarZ = payload.hasTarget ? payload.targetZ : localPosition_.z;
                        UpdateEntityPosition(localEntityId_, localPosition_, tarX, tarZ, payload.hasTarget);
                    }
                    return;
                }
                UpsertRemoteActor(payload);
            }
            else if constexpr (std::is_same_v<T, net::ActorStopEvent>)
            {
                const core::Vec3 pos = SnapToFloor(payload.cur);
                EntityId id = store_.FindBySerial(EntityKind::Player, payload.serial);
                if (!id.IsValid())
                {
                    id = store_.FindBySerial(EntityKind::Monster, payload.serial);
                }
                if (id.IsValid())
                {
                    UpdateEntityPosition(id, pos, pos.x, pos.z, false);
                }
                if (localSerial_ != 0 && payload.serial == localSerial_)
                {
                    localPosition_ = pos;
                }
            }
            else if constexpr (std::is_same_v<T, net::ActorDespawnEvent>)
            {
                const EntityKind kind = MapActorKind(payload.kind);
                EntityId id = store_.FindBySerial(kind, payload.serial);
                if (!id.IsValid() && payload.netIndex != 0)
                {
                    id = store_.FindByIndex(kind, payload.netIndex);
                }
                if (id.IsValid() && id != localEntityId_)
                {
                    store_.Destroy(id);
                }
                if (payload.serial != 0)
                {
                    actorHpBySerial_.erase(payload.serial);
                }
            }
            else if constexpr (std::is_same_v<T, net::MoveErrorEvent>)
            {
                ++moveErrorCount_;
                lastMoveErrorCode_ = payload.errCode;
                localPosition_ = payload.cur;
                if (localEntityId_.IsValid())
                {
                    UpdateEntityPosition(localEntityId_, localPosition_, localPosition_.x, localPosition_.z, false);
                }
            }
            else if constexpr (std::is_same_v<T, net::OtherShapeEvent>)
            {
                EntityId id = store_.FindBySerial(EntityKind::Player, payload.serial);
                if (!id.IsValid() && payload.index != 0)
                {
                    id = store_.FindByIndex(EntityKind::Player, payload.index);
                }
                if (!id.IsValid())
                {
                    SpawnDesc desc;
                    desc.kind = EntityKind::Player;
                    desc.netIndex = payload.index;
                    desc.netSerial = payload.serial;
                    desc.position = localPosition_;
                    desc.raceCode = payload.recIndex;
                    desc.flags = EntityFlag::Alive;
                    id = store_.Spawn(desc);
                }
                if (id.IsValid())
                {
                    const std::uint32_t dense = store_.DenseIndexOf(id);
                    if (dense < store_.Count())
                    {
                        EntityColumns cols = store_.Columns();
                        if (payload.recIndex != 0 || !payload.name.empty())
                        {
                            cols.raceCode[dense] = payload.recIndex;
                        }
                        static constexpr std::array<std::size_t, 8> kWireToEquipSlot = {
                            0u, // [0] Upper -> 0
                            1u, // [1] Lower -> 1
                            2u, // [2] Glove -> 2
                            3u, // [3] Shoe -> 3
                            9u, // [4] Helmet -> 9 (ArmorHelmet)
                            7u, // [5] Shield -> 7
                            5u, // [6] Weapon -> 5
                            6u, // [7] Cloak -> 6
                        };
                        std::uint8_t maxUpgrade = 0;
                        for (std::size_t i = 0; i < 8; ++i)
                        {
                            const std::uint16_t partIdx = payload.modelPerPart[i].partIndex;
                            if (i != 4 || partIdx != 0xFFFFu)
                            {
                                cols.equipParts[dense][kWireToEquipSlot[i]] = partIdx;
                            }
                            const std::uint8_t lv = static_cast<std::uint8_t>(payload.modelPerPart[i].lv & 0x0Fu);
                            if (lv > maxUpgrade && lv <= 9)
                            {
                                maxUpgrade = lv;
                            }
                        }
                        cols.upgradeLevel[dense] = maxUpgrade;
                    }
                }
            }
            else if constexpr (std::is_same_v<T, net::AttackGenResult>)
            {
                EntityId id = store_.FindBySerial(EntityKind::Player, payload.attackerSerial);
                if (!id.IsValid())
                {
                    id = store_.FindBySerial(EntityKind::Monster, payload.attackerSerial);
                }
                if (id.IsValid())
                {
                    const std::uint32_t dense = store_.DenseIndexOf(id);
                    if (dense < store_.Count())
                    {
                        store_.Columns().animState[dense] = 2u; // Combat
                    }
                }
                if (combat_ != nullptr)
                {
                    combat_->OnAttackGen(payload, store_);
                }
                for (const net::AttackDamageEntry& dmg : payload.damages)
                {
                    ApplyDamageToActorHp(dmg.dstSerial, dmg.damage);
                }
            }
            else if constexpr (std::is_same_v<T, net::AttackSkillResult>)
            {
                EntityId id = store_.FindBySerial(EntityKind::Player, payload.attackerSerial);
                if (!id.IsValid())
                {
                    id = store_.FindBySerial(EntityKind::Monster, payload.attackerSerial);
                }
                if (id.IsValid())
                {
                    const std::uint32_t dense = store_.DenseIndexOf(id);
                    if (dense < store_.Count())
                    {
                        store_.Columns().animState[dense] = 2u;
                    }
                }
                if (combat_ != nullptr)
                {
                    combat_->OnAttackSkill(payload, store_);
                }
                for (const net::AttackDamageEntry& dmg : payload.damages)
                {
                    ApplyDamageToActorHp(dmg.dstSerial, dmg.damage);
                }
            }
            else if constexpr (std::is_same_v<T, net::AttackForceResult>)
            {
                EntityId id = store_.FindBySerial(EntityKind::Player, payload.attackerSerial);
                if (!id.IsValid())
                {
                    id = store_.FindBySerial(EntityKind::Monster, payload.attackerSerial);
                }
                if (id.IsValid())
                {
                    const std::uint32_t dense = store_.DenseIndexOf(id);
                    if (dense < store_.Count())
                    {
                        store_.Columns().animState[dense] = 2u;
                    }
                }
                if (combat_ != nullptr)
                {
                    combat_->OnAttackForce(payload, store_);
                }
                for (const net::AttackDamageEntry& dmg : payload.damages)
                {
                    ApplyDamageToActorHp(dmg.dstSerial, dmg.damage);
                }
            }
            else if constexpr (std::is_same_v<T, net::ActorDieEvent>)
            {
                if (payload.serial != 0)
                {
                    ActorHpState& st = actorHpBySerial_[payload.serial];
                    st.hp = 0;
                    st.dead = true;
                    st.hitSeen = true;
                }
                if (combat_ != nullptr)
                {
                    combat_->OnActorDie(payload.serial, store_);
                }
                else
                {
                    EntityId id = store_.FindBySerial(EntityKind::Player, payload.serial);
                    if (!id.IsValid())
                    {
                        id = store_.FindBySerial(EntityKind::Monster, payload.serial);
                    }
                    if (id.IsValid())
                    {
                        const std::uint32_t dense = store_.DenseIndexOf(id);
                        if (dense < store_.Count())
                        {
                            EntityColumns cols = store_.Columns();
                            cols.flags[dense] &= ~(EntityFlag::Alive | EntityFlag::Moving);
                            cols.flags[dense] |= EntityFlag::Corpse;
                            cols.animState[dense] = 3u;
                        }
                    }
                }
            }
            else if constexpr (std::is_same_v<T, net::BuffStateEvent>)
            {
                if (combat_ != nullptr)
                {
                    combat_->OnBuffEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::InvenDownloadEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyInvenDownload(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::QuestDownloadEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ApplyQuestDownload(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::PartyMemberEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyPartyMemberEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::GuildStateEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyGuildEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::ChipWarStateEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyChipWarEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::MountStateEvent>)
            {
                if (mods_ != nullptr)
                {
                    mods_->ApplyMountState(payload, localSerial_);
                }
            }
            else if constexpr (std::is_same_v<T, net::ItemLockStateEvent>)
            {
                if (mods_ != nullptr)
                {
                    mods_->ApplyItemLockState(payload, rpg_);
                }
            }
            else if constexpr (std::is_same_v<T, net::ItemLockErrorEvent>)
            {
                if (mods_ != nullptr)
                {
                    mods_->ApplyItemLockError(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::VitalsChangedEvent>)
            {
                if (payload.hp.has_value())
                {
                    hp_ = *payload.hp;
                }
                if (payload.sp.has_value())
                {
                    sp_ = *payload.sp;
                }
                if (payload.fp.has_value())
                {
                    fp_ = *payload.fp;
                }
                if (payload.dp.has_value())
                {
                    dp_ = *payload.dp;
                }
                if (payload.maxHp.has_value())
                {
                    maxHp_ = *payload.maxHp;
                }
                if (payload.maxSp.has_value())
                {
                    maxSp_ = *payload.maxSp;
                }
                if (payload.maxFp.has_value())
                {
                    maxFp_ = *payload.maxFp;
                }
                if (payload.maxDp.has_value())
                {
                    maxDp_ = *payload.maxDp;
                }
            }
            else if constexpr (std::is_same_v<T, net::ItemBoxCreateEvent>)
            {
                const core::Vec3 pos = SnapToFloor(payload.position);
                bool updated = false;
                for (GroundItemBox& box : groundItemBoxes_)
                {
                    if (box.serial == payload.serial)
                    {
                        box.netIndex = payload.netIndex;
                        box.tableCode = payload.tableCode;
                        box.itemIndex = payload.itemIndex;
                        box.position = pos;
                        box.ownerSerial = payload.ownerSerial;
                        updated = true;
                        break;
                    }
                }
                if (!updated)
                {
                    groundItemBoxes_.push_back(GroundItemBox{payload.netIndex, payload.serial, payload.tableCode,
                                                             payload.itemIndex, pos, payload.ownerSerial});
                }

                EntityId id = store_.FindBySerial(EntityKind::ItemBox, payload.serial);
                if (!id.IsValid())
                {
                    SpawnDesc desc;
                    desc.kind = EntityKind::ItemBox;
                    desc.netIndex = payload.netIndex;
                    desc.netSerial = payload.serial;
                    desc.position = pos;
                    desc.flags = EntityFlag::Alive;
                    id = store_.Spawn(desc);
                }
                if (id.IsValid())
                {
                    UpdateEntityPosition(id, pos, pos.x, pos.z, false);
                    const std::uint32_t dense = store_.DenseIndexOf(id);
                    if (dense < store_.Count() && payload.netIndex != 0)
                    {
                        store_.Columns().netIndex[dense] = payload.netIndex;
                    }
                }
            }
            else if constexpr (std::is_same_v<T, net::ItemBoxDestroyEvent>)
            {
                RemoveGroundItemBox(payload.serial);
            }
            else if constexpr (std::is_same_v<T, net::LootResultEvent>)
            {
                if (payload.errCode == 0)
                {
                    if (rpg_ != nullptr)
                    {
                        RpgItem looted;
                        looted.serial = payload.itemSerial;
                        looted.tableCode = payload.tableCode;
                        looted.itemIndex = payload.itemIndex;
                        looted.quantity = std::max<std::uint32_t>(1u, payload.quantityOrDur);
                        looted.durability = payload.quantityOrDur;
                        (void)rpg_->AddItemToBag(looted);
                    }
                    bool removedBySerial = false;
                    for (const GroundItemBox& box : groundItemBoxes_)
                    {
                        if (box.serial == payload.itemSerial)
                        {
                            RemoveGroundItemBox(box.serial);
                            removedBySerial = true;
                            break;
                        }
                    }
                    if (!removedBySerial)
                    {
                        std::uint32_t bestBoxSerial = 0;
                        float bestDistSq = std::numeric_limits<float>::max();
                        for (const GroundItemBox& box : groundItemBoxes_)
                        {
                            if (box.tableCode == payload.tableCode && box.itemIndex == payload.itemIndex)
                            {
                                const float dx = box.position.x - localPosition_.x;
                                const float dz = box.position.z - localPosition_.z;
                                const float dSq = dx * dx + dz * dz;
                                if (dSq < bestDistSq)
                                {
                                    bestDistSq = dSq;
                                    bestBoxSerial = box.serial;
                                }
                            }
                        }
                        if (bestBoxSerial != 0)
                        {
                            RemoveGroundItemBox(bestBoxSerial);
                        }
                    }
                }
            }
            else if constexpr (std::is_same_v<T, net::EquipResultEvent>)
            {
                if (payload.errCode == 0 && rpg_ != nullptr)
                {
                    (void)rpg_->ReconcileEquipResult(payload.isEquip, payload.slot, payload.itemSerial);
                }
            }
            else if constexpr (std::is_same_v<T, net::ShopResultEvent>)
            {
                if (payload.errCode == 0 && rpg_ != nullptr)
                {
                    rpg_->SetBalances(payload.newDalant, payload.newGold);
                }
            }
            else if constexpr (std::is_same_v<T, net::CurrencyDeltaEvent>)
            {
                if ((payload.dalant.has_value() || payload.gold.has_value()) && rpg_ != nullptr)
                {
                    const std::uint64_t nextDalant = payload.dalant.value_or(rpg_->Dalant());
                    const std::uint64_t nextGold = payload.gold.value_or(rpg_->Gold());
                    rpg_->SetBalances(nextDalant, nextGold);
                }
                if (payload.exp.has_value())
                {
                    localExp_ = *payload.exp;
                }
                if (payload.level.has_value())
                {
                    localLevel_ = *payload.level;
                }
            }
            else if constexpr (std::is_same_v<T, net::PartyInviteEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->RecordPendingPartyInvite(payload.inviterIndex, payload.inviterSerial,
                                                       payload.inviterName);
                }
            }
            else if constexpr (std::is_same_v<T, net::QuestProgressEvent>)
            {
                if (rpg_ != nullptr)
                {
                    rpg_->ReconcileQuestProgress(payload.questSlot, payload.questCode, payload.progressCount,
                                                 payload.completed);
                }
            }
            else if constexpr (std::is_same_v<T, net::PatriarchEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyPatriarchEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::VoteEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyVoteEvent(payload);
                }
            }
            else if constexpr (std::is_same_v<T, net::NuclearEvent>)
            {
                if (endgame_ != nullptr)
                {
                    endgame_->ApplyNuclearEvent(payload);
                }
            }
            else
            {
                (void)payload;
                ApplyWave3Event(ev);
            }
        },
        ev.data);
}
} // namespace synaptix::world
