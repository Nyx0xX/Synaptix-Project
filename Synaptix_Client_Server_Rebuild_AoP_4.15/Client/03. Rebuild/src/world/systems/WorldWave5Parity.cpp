#include "world/WorldWave5Parity.h"

#include <algorithm>

namespace synaptix::world
{
namespace
{
[[nodiscard]] std::size_t PotionGroupIndex(PotionCooldownGroup group) noexcept
{
    const auto idx = static_cast<std::size_t>(group);
    return (idx < WorldWave5Parity::kPotionGroupCount) ? idx : 0u;
}
} // namespace

void WorldWave5Parity::SetActorCrowdControl(std::uint32_t actorSerial, bool stunned, float stunSec, bool frozen,
                                            float frozenSec, bool stiff, float stiffSec)
{
    if (actorSerial == 0u)
    {
        return;
    }
    ActorControlFlags& flags = actorFlags_[actorSerial];
    flags.stunned = stunned;
    flags.stunSec = stunned ? std::max(0.0f, stunSec) : 0.0f;
    flags.frozen = frozen;
    flags.frozenSec = frozen ? std::max(0.0f, frozenSec) : 0.0f;
    flags.stiff = stiff;
    flags.stiffSec = stiff ? std::max(0.0f, stiffSec) : 0.0f;
}

void WorldWave5Parity::ApplyStiffLock(std::uint32_t actorSerial, bool locked, float durationSec)
{
    if (actorSerial == 0u)
    {
        return;
    }
    ActorControlFlags& flags = actorFlags_[actorSerial];
    flags.stiff = locked;
    flags.stiffSec = locked ? std::max(0.0f, durationSec) : 0.0f;
}

void WorldWave5Parity::SetActorStealth(std::uint32_t actorSerial, bool stealth, float durationSec)
{
    if (actorSerial == 0u)
    {
        return;
    }
    ActorControlFlags& flags = actorFlags_[actorSerial];
    flags.stealth = stealth;
    flags.stealthSec = stealth ? std::max(0.0f, durationSec) : 0.0f;
}

void WorldWave5Parity::TriggerHitFlash(std::uint32_t actorSerial, float durationSec)
{
    if (actorSerial == 0u || durationSec <= 0.0f)
    {
        return;
    }
    ActorControlFlags& flags = actorFlags_[actorSerial];
    flags.hitFlashTimerSec = std::max(flags.hitFlashTimerSec, durationSec);
}

void WorldWave5Parity::ClearActorFlags(std::uint32_t actorSerial) noexcept
{
    actorFlags_.erase(actorSerial);
}

ActorControlFlags WorldWave5Parity::GetActorFlags(std::uint32_t actorSerial) const noexcept
{
    const auto it = actorFlags_.find(actorSerial);
    return (it != actorFlags_.end()) ? it->second : ActorControlFlags{};
}

bool WorldWave5Parity::CanActorMove(std::uint32_t actorSerial) const noexcept
{
    return GetActorFlags(actorSerial).CanMove();
}

bool WorldWave5Parity::CanActorAttack(std::uint32_t actorSerial) const noexcept
{
    return GetActorFlags(actorSerial).CanAttack();
}

void WorldWave5Parity::SetDefaultPotionCooldown(PotionCooldownGroup group, float cooldownSec) noexcept
{
    defaultCooldowns_[PotionGroupIndex(group)] = std::max(0.0f, cooldownSec);
}

bool WorldWave5Parity::CanUsePotion(PotionCooldownGroup group) const noexcept
{
    const auto idx = static_cast<std::size_t>(group);
    if (idx >= kPotionGroupCount)
    {
        return false;
    }
    return cooldownRemaining_[idx] <= 0.0f;
}

bool WorldWave5Parity::TryUsePotion(PotionCooldownGroup group, float overrideCooldownSec) noexcept
{
    const auto idx = static_cast<std::size_t>(group);
    if (idx >= kPotionGroupCount || cooldownRemaining_[idx] > 0.0f)
    {
        return false;
    }
    cooldownRemaining_[idx] = (overrideCooldownSec >= 0.0f) ? overrideCooldownSec : defaultCooldowns_[idx];
    return true;
}

float WorldWave5Parity::PotionCooldownRemaining(PotionCooldownGroup group) const noexcept
{
    const auto idx = static_cast<std::size_t>(group);
    return (idx < kPotionGroupCount) ? cooldownRemaining_[idx] : 0.0f;
}

void WorldWave5Parity::ResetPotionCooldowns() noexcept
{
    cooldownRemaining_.fill(0.0f);
}

bool WorldWave5Parity::DecayEquipmentDurability(RpgSystems& rpg, std::uint8_t equipSlot, std::uint32_t lossAmount,
                                                std::uint32_t* outRemaining) noexcept
{
    if (equipSlot >= kEquipSlots || rpg.EquipSlot(equipSlot).IsEmpty())
    {
        return false;
    }
    const RpgItem& item = rpg.EquipSlot(equipSlot);
    const std::uint32_t remaining = (item.durability > lossAmount) ? (item.durability - lossAmount) : 0u;
    (void)rpg.ApplyEquipmentDurability(equipSlot, remaining);
    if (remaining == 0u)
    {
        weaponBreakMask_ = static_cast<std::uint8_t>(weaponBreakMask_ | static_cast<std::uint8_t>(1u << equipSlot));
    }
    if (outRemaining != nullptr)
    {
        *outRemaining = remaining;
    }
    return true;
}

void WorldWave5Parity::SetWeaponDurabilityFromNet(RpgSystems* rpg, std::uint8_t attPart, std::uint32_t durability) noexcept
{
    if (attPart < kEquipSlots)
    {
        if (durability == 0u)
        {
            weaponBreakMask_ = static_cast<std::uint8_t>(weaponBreakMask_ | static_cast<std::uint8_t>(1u << attPart));
        }
        else
        {
            weaponBreakMask_ =
                static_cast<std::uint8_t>(weaponBreakMask_ & static_cast<std::uint8_t>(~(1u << attPart)));
        }
        if (rpg != nullptr)
        {
            (void)rpg->ApplyEquipmentDurability(attPart, durability);
        }
    }
}

bool WorldWave5Parity::IsEquipmentBroken(const RpgSystems& rpg, std::uint8_t equipSlot) const noexcept
{
    if (equipSlot >= kEquipSlots)
    {
        return false;
    }
    const RpgItem& item = rpg.EquipSlot(equipSlot);
    if (item.IsEmpty())
    {
        return false;
    }
    return item.durability == 0u || ((weaponBreakMask_ & static_cast<std::uint8_t>(1u << equipSlot)) != 0u);
}

RepairCostPreview WorldWave5Parity::ComputeRepairCostPreview(const RpgSystems& rpg,
                                                             std::uint64_t dalantPerPoint) noexcept
{
    RepairCostPreview preview{};
    for (std::uint8_t slot = 0; slot < kEquipSlots; ++slot)
    {
        const RpgItem& item = rpg.EquipSlot(slot);
        if (!item.IsEmpty() && item.maxDurability > item.durability)
        {
            const std::uint32_t missing = item.maxDurability - item.durability;
            preview.missingDurabilityTotal += missing;
            if (item.durability == 0u)
            {
                ++preview.brokenSlotCount;
            }
        }
    }
    preview.totalDalantCost = static_cast<std::uint64_t>(preview.missingDurabilityTotal) * dalantPerPoint;
    return preview;
}

void WorldWave5Parity::SetBulletCount(std::uint8_t bulletSlot, std::uint32_t count) noexcept
{
    if (bulletSlot < kBulletSlotCount)
    {
        bulletCounts_[bulletSlot] = count;
    }
}

std::uint32_t WorldWave5Parity::BulletCount(std::uint8_t bulletSlot) const noexcept
{
    return (bulletSlot < kBulletSlotCount) ? bulletCounts_[bulletSlot] : 0u;
}

bool WorldWave5Parity::CanConsumeAmmo(std::uint8_t bulletSlot, std::uint32_t amount) const noexcept
{
    return bulletSlot < kBulletSlotCount && bulletCounts_[bulletSlot] >= amount;
}

bool WorldWave5Parity::ConsumeAmmo(std::uint8_t bulletSlot, std::uint32_t amount) noexcept
{
    if (amount == 0u)
    {
        return bulletSlot < kBulletSlotCount;
    }
    if (!CanConsumeAmmo(bulletSlot, amount))
    {
        return false;
    }
    bulletCounts_[bulletSlot] -= amount;
    return true;
}

void WorldWave5Parity::ApplyRaceCouncil(const std::array<std::string, 13>& councilNames)
{
    bonusState_.patriarchName = councilNames[0];
    for (std::size_t i = 0; i < 4u; ++i)
    {
        bonusState_.archons[i] = councilNames[1u + i];
        bonusState_.subLeaders[i] = councilNames[9u + i];
    }
    bonusState_.commanderActive = !bonusState_.patriarchName.empty();
    RecomputeBonusMultipliers();
}

void WorldWave5Parity::ApplyTaxPool(std::uint64_t taxPool) noexcept
{
    bonusState_.raceTaxPool = taxPool;
}

void WorldWave5Parity::SetRaceCommanderActive(bool active, std::uint8_t bonusPercent) noexcept
{
    bonusState_.commanderActive = active;
    bonusState_.raceBonusPercent = active ? std::min<std::uint8_t>(bonusPercent, 100u) : 0u;
    RecomputeBonusMultipliers();
}

void WorldWave5Parity::SetPcBangBonus(bool active, std::uint32_t remainSec) noexcept
{
    bonusState_.pcBangActive = active;
    bonusState_.pcBangRemainSec = active ? remainSec : 0u;
    RecomputeBonusMultipliers();
}

void WorldWave5Parity::SetFatigueState(std::uint8_t stage, std::uint32_t restHours, std::uint32_t playTimeSec) noexcept
{
    bonusState_.fatigueStage = std::min<std::uint8_t>(stage, 2u);
    bonusState_.restHours = restHours;
    bonusState_.playTimeSec = playTimeSec;
    RecomputeBonusMultipliers();
}

void WorldWave5Parity::RecomputeBonusMultipliers() noexcept
{
    float baseMult = 1.0f;
    if (bonusState_.fatigueStage == 1u)
    {
        baseMult = 0.5f;
    }
    else if (bonusState_.fatigueStage >= 2u)
    {
        baseMult = 0.0f;
    }
    float bonusAdd = 0.0f;
    if (bonusState_.pcBangActive)
    {
        bonusAdd += 0.25f;
    }
    if (bonusState_.commanderActive)
    {
        bonusAdd += static_cast<float>(bonusState_.raceBonusPercent) * 0.01f;
    }
    bonusState_.expMultiplier = (baseMult > 0.0f) ? (baseMult + bonusAdd) : 0.0f;
    bonusState_.dropMultiplier = (baseMult > 0.0f) ? (baseMult + (bonusState_.pcBangActive ? 0.15f : 0.0f)) : 0.0f;
}

void WorldWave5Parity::PruneIdleActors() noexcept
{
    for (auto it = actorFlags_.begin(); it != actorFlags_.end();)
    {
        const ActorControlFlags& f = it->second;
        if (!f.stunned && !f.frozen && !f.stiff && !f.stealth && f.hitFlashTimerSec <= 0.0f)
        {
            it = actorFlags_.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void WorldWave5Parity::Step(float dtSeconds)
{
    if (dtSeconds <= 0.0f)
    {
        return;
    }

    for (float& rem : cooldownRemaining_)
    {
        if (rem > 0.0f)
        {
            rem = std::max(0.0f, rem - dtSeconds);
        }
    }

    for (auto& [serial, flags] : actorFlags_)
    {
        (void)serial;
        if (flags.stunned && flags.stunSec > 0.0f)
        {
            flags.stunSec = std::max(0.0f, flags.stunSec - dtSeconds);
            if (flags.stunSec <= 0.0f)
            {
                flags.stunned = false;
            }
        }
        if (flags.frozen && flags.frozenSec > 0.0f)
        {
            flags.frozenSec = std::max(0.0f, flags.frozenSec - dtSeconds);
            if (flags.frozenSec <= 0.0f)
            {
                flags.frozen = false;
            }
        }
        if (flags.stiff && flags.stiffSec > 0.0f)
        {
            flags.stiffSec = std::max(0.0f, flags.stiffSec - dtSeconds);
            if (flags.stiffSec <= 0.0f)
            {
                flags.stiff = false;
            }
        }
        if (flags.stealth && flags.stealthSec > 0.0f)
        {
            flags.stealthSec = std::max(0.0f, flags.stealthSec - dtSeconds);
            if (flags.stealthSec <= 0.0f)
            {
                flags.stealth = false;
            }
        }
        if (flags.hitFlashTimerSec > 0.0f)
        {
            flags.hitFlashTimerSec = std::max(0.0f, flags.hitFlashTimerSec - dtSeconds);
        }
    }
    PruneIdleActors();
}
} // namespace synaptix::world
