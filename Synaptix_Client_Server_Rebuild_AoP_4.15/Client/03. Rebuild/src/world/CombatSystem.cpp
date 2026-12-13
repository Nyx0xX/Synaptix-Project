#include "world/CombatSystem.h"

#include "assets/MiscAssets.h"
#include "core/File.h"
#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace synaptix::world
{
namespace
{
constexpr float kPi = 3.14159265358979323846f;

float WrapAngleRadians(float a) noexcept
{
    while (a > kPi)
    {
        a -= 2.0f * kPi;
    }
    while (a < -kPi)
    {
        a += 2.0f * kPi;
    }
    return a;
}

bool IsTargetableEntity(std::uint32_t flags, EntityKind kind) noexcept
{
    if ((flags & EntityFlag::Alive) == 0 || (flags & EntityFlag::Corpse) != 0 ||
        (flags & EntityFlag::LocalAvatar) != 0)
    {
        return false;
    }
    return kind == EntityKind::Player || kind == EntityKind::Monster || kind == EntityKind::Animus ||
           kind == EntityKind::GuardTower || kind == EntityKind::ParkingUnit;
}

template <typename T>
void StepAndCompact(std::vector<T>& items, float dtSeconds, auto&& updateFn)
{
    std::size_t writeIdx = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        items[i].ageSec += dtSeconds;
        if (items[i].ageSec < items[i].lifeSec)
        {
            updateFn(items[i], dtSeconds);
            if (writeIdx != i)
            {
                items[writeIdx] = items[i];
            }
            ++writeIdx;
        }
    }
    items.resize(writeIdx);
}
} // namespace

CombatSystem::CombatSystem(VfxBudgetConfig budget) noexcept : budget_(budget)
{
    particles_.reserve(static_cast<std::size_t>(budget_.maxProjectiles) + budget_.maxBursts);
    groundLights_.reserve(budget_.maxGroundLights);
    damagePopups_.reserve(budget_.maxDamagePopups);
}

EntityId CombatSystem::PickTargetByRay(const EntityStore& store, const core::Vec3& rayOrigin,
                                       const core::Vec3& rayDir, float maxDist, EntityId excludeId) const noexcept
{
    const float dirLenSq = rayDir.x * rayDir.x + rayDir.y * rayDir.y + rayDir.z * rayDir.z;
    if (dirLenSq <= 1e-8f)
    {
        return {};
    }
    const float invLen = 1.0f / std::sqrt(dirLenSq);
    const float dx = rayDir.x * invLen;
    const float dy = rayDir.y * invLen;
    const float dz = rayDir.z * invLen;

    const ConstEntityColumns cols = store.ConstColumns();
    const std::uint32_t count = store.Count();
    EntityId bestId{};
    float bestT = maxDist;

    for (std::uint32_t i = 0; i < count; ++i)
    {
        const EntityId id = store.IdAtDense(i);
        if (id == excludeId || !IsTargetableEntity(cols.flags[i], cols.kind[i]))
        {
            continue;
        }
        const float cx = cols.x[i];
        const float cy = cols.y[i] + 9.0f;
        const float cz = cols.z[i];
        const float r = std::max(cols.radius[i], 10.0f);

        const float ocx = cx - rayOrigin.x;
        const float ocy = cy - rayOrigin.y;
        const float ocz = cz - rayOrigin.z;
        const float proj = ocx * dx + ocy * dy + ocz * dz;
        if (proj < 0.0f || proj > bestT + r)
        {
            continue;
        }
        const float distSqToRay = (ocx * ocx + ocy * ocy + ocz * ocz) - proj * proj;
        const float rSq = r * r;
        if (distSqToRay <= rSq)
        {
            const float hitT = std::max(0.0f, proj - std::sqrt(rSq - distSqToRay));
            if (hitT < bestT)
            {
                bestT = hitT;
                bestId = id;
            }
        }
    }
    return bestId;
}

EntityId CombatSystem::CycleTabTarget(const EntityStore& store, const core::Vec3& playerPos, float playerYaw,
                                      EntityId currentTarget, float maxDist)
{
    struct Candidate
    {
        EntityId id;
        float score;
        bool inCone;
    };

    const ConstEntityColumns cols = store.ConstColumns();
    const std::uint32_t count = store.Count();
    const float maxDistSq = maxDist * maxDist;

    std::vector<Candidate> candidates;
    candidates.reserve(64);

    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (!IsTargetableEntity(cols.flags[i], cols.kind[i]))
        {
            continue;
        }
        const float vx = cols.x[i] - playerPos.x;
        const float vz = cols.z[i] - playerPos.z;
        const float distSq = vx * vx + vz * vz;
        if (distSq > maxDistSq)
        {
            continue;
        }
        const float dist = std::sqrt(distSq);
        const float targetYaw = std::atan2(vx, vz);
        const float angleDiffDeg = std::abs(WrapAngleRadians(targetYaw - playerYaw)) * (180.0f / kPi);
        const float coneHalfDeg = std::max(5.0f, 90.0f * std::pow(0.75f, std::floor(dist / 5.0f)));
        const bool inCone = (dist < 6.0f) || (angleDiffDeg <= coneHalfDeg);
        const float score = dist + angleDiffDeg * 0.35f;
        candidates.push_back(Candidate{store.IdAtDense(i), score, inCone});
    }

    if (candidates.empty())
    {
        return {};
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b)
              {
                  if (a.inCone != b.inCone)
                  {
                      return a.inCone > b.inCone;
                  }
                  return a.score < b.score;
              });

    if (currentTarget.IsValid())
    {
        if (std::find(recentTabHistory_.begin(), recentTabHistory_.end(), currentTarget) == recentTabHistory_.end())
        {
            if (recentTabHistory_.size() >= 10)
            {
                recentTabHistory_.erase(recentTabHistory_.begin());
            }
            recentTabHistory_.push_back(currentTarget);
        }

        for (const Candidate& c : candidates)
        {
            if (c.id != currentTarget &&
                std::find(recentTabHistory_.begin(), recentTabHistory_.end(), c.id) == recentTabHistory_.end())
            {
                return c.id;
            }
        }
        recentTabHistory_.clear();
        for (const Candidate& c : candidates)
        {
            if (c.id != currentTarget)
            {
                return c.id;
            }
        }
    }

    return candidates.front().id;
}

void CombatSystem::SelectTarget(EntityId id, std::uint32_t serial) noexcept
{
    selectedTarget_ = id;
    selectedTargetSerial_ = serial;
}

bool CombatSystem::ComputeApproachMove(const core::Vec3& selfPos, const core::Vec3& targetPos, float attackRange,
                                       float maxStepDist, core::Vec3& outNextPos) noexcept
{
    const float clampedRange = std::max(0.0f, attackRange);
    const float dx = targetPos.x - selfPos.x;
    const float dz = targetPos.z - selfPos.z;
    const float dist = std::sqrt(dx * dx + dz * dz);
    if (!(dist > clampedRange) || dist <= 1e-6f)
    {
        outNextPos = selfPos;
        return false;
    }

    const float needed = dist - clampedRange;
    const float step = std::min(std::max(0.0f, maxStepDist), needed);
    const float invDist = 1.0f / dist;
    outNextPos = {selfPos.x + dx * invDist * step, selfPos.y, selfPos.z + dz * invDist * step};
    return true;
}

std::string CombatSystem::FormatAbilityTooltip(std::uint16_t abilityId)
{
    switch (abilityId)
    {
    case 0u:
        return "Basic Attack - Standard weapon strike on target.";
    case 1u:
        return "Power Slash (F1) - Heavy melee strike dealing bonus physical damage.";
    case 2u:
        return "Shield Bash (F2) - Disrupts the target and deals blunt impact damage.";
    case 3u:
        return "Piercing Shot (F3) - Focused ranged attack that penetrates armor.";
    case 4u:
        return "Force Bolt (F4) - Launches an elemental force projectile at the target.";
    case 5u:
        return "Whirlwind Strike (F5) - Sweeping area attack hitting nearby enemies.";
    case 6u:
        return "Battle Cry (F6) - Boosts combat attack power for a short duration.";
    case 7u:
        return "Defensive Stance (F7) - Increases defense and damage mitigation.";
    case 8u:
        return "Healing Force (F8) - Restores HP using elemental force energy.";
    case 9u:
        return "Sprint Surge (F9) - Temporarily increases movement speed.";
    case 10u:
        return "Tactical Recall (F10) - Utility combat maneuver or quick-slot action.";
    default:
        return "Ability #" + std::to_string(abilityId) + " - Hotbar skill or assigned item.";
    }
}

void CombatSystem::RegisterAbilitySpec(std::uint16_t abilityId, const AbilitySpec& spec)
{
    abilitySpecs_[abilityId] = spec;
}

AbilitySpec CombatSystem::ResolveAbilitySpec(std::uint16_t abilityId) const noexcept
{
    if (const auto it = abilitySpecs_.find(abilityId); it != abilitySpecs_.end())
    {
        return it->second;
    }
    switch (abilityId)
    {
    case 0u:
        return AbilitySpec{0u, 0u, 60.0f, 0.8f, 0.1f, false};
    case 1u:
        return AbilitySpec{0u, 20u, 65.0f, 1.5f, 0.2f, false};
    case 2u:
        return AbilitySpec{0u, 25u, 65.0f, 2.0f, 0.2f, false};
    case 3u:
        return AbilitySpec{0u, 20u, 220.0f, 1.5f, 0.2f, false};
    case 4u:
        return AbilitySpec{30u, 0u, 220.0f, 1.5f, 0.35f, true};
    case 5u:
        return AbilitySpec{0u, 35u, 80.0f, 3.0f, 0.25f, false};
    case 6u:
        return AbilitySpec{0u, 25u, 0.0f, 10.0f, 0.2f, false};
    case 7u:
        return AbilitySpec{0u, 25u, 0.0f, 10.0f, 0.2f, false};
    case 8u:
        return AbilitySpec{40u, 0u, 0.0f, 3.0f, 0.35f, true};
    case 9u:
        return AbilitySpec{0u, 30u, 0.0f, 12.0f, 0.15f, false};
    case 10u:
        return AbilitySpec{15u, 15u, 0.0f, 5.0f, 0.2f, false};
    default:
        return AbilitySpec{20u, 0u, 180.0f, 1.5f, 0.2f, false};
    }
}

AbilityGateResult CombatSystem::CanExecuteAbility(std::uint16_t abilityId, std::uint32_t currentFp,
                                                  std::uint32_t currentSp, float distanceToTarget) const
{
    if (cast_.active)
    {
        return {false, "Cast already in progress"};
    }
    const float remainingCd = CooldownRemaining(abilityId);
    if (remainingCd > 0.0f)
    {
        return {false, std::format("Ability on cooldown ({:.1f}s remaining)", remainingCd)};
    }
    const AbilitySpec spec = ResolveAbilitySpec(abilityId);
    if (currentFp < spec.fpCost)
    {
        return {false, std::format("Insufficient FP (need {}, have {})", spec.fpCost, currentFp)};
    }
    if (currentSp < spec.spCost)
    {
        return {false, std::format("Insufficient SP (need {}, have {})", spec.spCost, currentSp)};
    }
    if (spec.maxRange > 0.0f && distanceToTarget > spec.maxRange)
    {
        return {false, std::format("Target out of range ({:.1f} > {:.1f})", distanceToTarget, spec.maxRange)};
    }
    return {true, {}};
}

bool CombatSystem::BeginCast(std::uint16_t abilityId, bool isForce, float castDurationSec, float cooldownSec,
                             EntityId target)
{
    if (cast_.active || CooldownRemaining(abilityId) > 0.0f)
    {
        return false;
    }
    if (cooldownSec > 0.0f)
    {
        cooldowns_[abilityId] = cooldownSec;
    }
    cast_.active = true;
    cast_.abilityId = abilityId;
    cast_.isForce = isForce;
    cast_.elapsedSec = 0.0f;
    cast_.durationSec = std::max(0.01f, castDurationSec);
    cast_.target = target;
    return true;
}

float CombatSystem::CooldownRemaining(std::uint16_t abilityId) const noexcept
{
    const auto it = cooldowns_.find(abilityId);
    return (it != cooldowns_.end()) ? std::max(0.0f, it->second) : 0.0f;
}

VfxSignificance CombatSystem::ClassifySignificance(std::uint32_t attackerSerial, std::uint32_t targetSerial,
                                                   const core::Vec3& worldPos) const noexcept
{
    if ((localSerial_ != 0 && (attackerSerial == localSerial_ || targetSerial == localSerial_)) ||
        (selectedTargetSerial_ != 0 &&
         (attackerSerial == selectedTargetSerial_ || targetSerial == selectedTargetSerial_)))
    {
        return VfxSignificance::CriticalLocalOrTarget;
    }
    const float dx = worldPos.x - cameraPos_.x;
    const float dy = worldPos.y - cameraPos_.y;
    const float dz = worldPos.z - cameraPos_.z;
    const float distSq = dx * dx + dy * dy + dz * dz;
    if (distSq <= budget_.nearRadius * budget_.nearRadius)
    {
        return VfxSignificance::NearCamera;
    }
    if (distSq <= budget_.midRadius * budget_.midRadius)
    {
        return VfxSignificance::MidRange;
    }
    return VfxSignificance::Culled;
}

core::Vec3 CombatSystem::ResolveEntityPos(const EntityStore& store, std::uint32_t serial,
                                          const core::Vec3& fallback) const noexcept
{
    if (serial == 0)
    {
        return fallback;
    }
    EntityId id = store.FindBySerial(EntityKind::Player, serial);
    if (!id.IsValid())
    {
        id = store.FindBySerial(EntityKind::Monster, serial);
    }
    if (!id.IsValid())
    {
        return fallback;
    }
    const std::uint32_t dense = store.DenseIndexOf(id);
    if (dense >= store.Count())
    {
        return fallback;
    }
    const ConstEntityColumns cols = store.ConstColumns();
    return {cols.x[dense], cols.y[dense], cols.z[dense]};
}

void CombatSystem::TrySpawnParticle(const ActiveVfxParticle& p)
{
    if (p.significance == VfxSignificance::Culled)
    {
        ++totalCulledByDistance_;
        return;
    }
    const std::size_t maxTotal = static_cast<std::size_t>(budget_.maxProjectiles) + budget_.maxBursts;
    if (spawnsThisFrame_ >= budget_.maxSpawnsPerFrame && p.significance != VfxSignificance::CriticalLocalOrTarget)
    {
        ++totalCulledByBudget_;
        return;
    }
    if (particles_.size() >= maxTotal)
    {
        if (p.significance == VfxSignificance::CriticalLocalOrTarget)
        {
            for (auto& existing : particles_)
            {
                if (existing.significance == VfxSignificance::MidRange)
                {
                    existing = p;
                    ++totalSpawned_;
                    return;
                }
            }
        }
        ++totalCulledByBudget_;
        return;
    }
    particles_.push_back(p);
    ++spawnsThisFrame_;
    ++totalSpawned_;
}

void CombatSystem::TrySpawnGroundLight(const ActiveVfxParticle& light)
{
    if (light.significance == VfxSignificance::Culled)
    {
        ++totalCulledByDistance_;
        return;
    }
    if (groundLights_.size() >= budget_.maxGroundLights)
    {
        if (light.significance == VfxSignificance::CriticalLocalOrTarget)
        {
            for (auto& existing : groundLights_)
            {
                if (existing.significance != VfxSignificance::CriticalLocalOrTarget)
                {
                    existing = light;
                    ++totalSpawned_;
                    return;
                }
            }
        }
        ++totalCulledByBudget_;
        return;
    }
    groundLights_.push_back(light);
    ++totalSpawned_;
}

void CombatSystem::TrySpawnDamagePopup(const core::Vec3& pos, std::uint32_t damage, bool critical)
{
    if (damage == 0 || damagePopups_.size() >= budget_.maxDamagePopups)
    {
        return;
    }
    damagePopups_.push_back(FloatingDamagePopup{pos, damage, critical, 0.0f, 0.9f});
}

void CombatSystem::EnqueueAttackVfx(std::uint32_t attackerSerial, VfxKind primaryKind,
                                    const std::array<float, 4>& color, bool critical, const core::Vec3& areaOverride,
                                    bool hasArea, const std::vector<net::AttackDamageEntry>& damages,
                                    const EntityStore& store)
{
    const core::Vec3 attackerPos = ResolveEntityPos(store, attackerSerial, cameraPos_);
    const std::uint32_t primaryTargetSerial = damages.empty() ? 0u : damages.front().dstSerial;
    const core::Vec3 targetFallback = hasArea ? areaOverride : attackerPos;
    const core::Vec3 primaryTargetPos = ResolveEntityPos(store, primaryTargetSerial, targetFallback);

    const VfxSignificance sig = ClassifySignificance(attackerSerial, primaryTargetSerial, primaryTargetPos);
    if (sig == VfxSignificance::Culled)
    {
        ++totalCulledByDistance_;
        return;
    }

    if (primaryKind == VfxKind::Projectile)
    {
        const core::Vec3 delta{primaryTargetPos.x - attackerPos.x, (primaryTargetPos.y - attackerPos.y),
                               primaryTargetPos.z - attackerPos.z};
        const float len = std::max(1.0f, std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z));
        const float speed = 180.0f;
        const float travelSec = std::clamp(len / speed, 0.08f, 0.45f);
        ActiveVfxParticle proj;
        proj.position = {attackerPos.x, attackerPos.y + 10.0f, attackerPos.z};
        proj.velocity = {delta.x / travelSec, delta.y / travelSec, delta.z / travelSec};
        proj.color = color;
        proj.size = critical ? 9.0f : 6.5f;
        proj.lifeSec = travelSec;
        proj.kind = VfxKind::Projectile;
        proj.significance = sig;
        TrySpawnParticle(proj);
    }

    if (hasArea)
    {
        ActiveVfxParticle ring;
        ring.position = {areaOverride.x, areaOverride.y + 1.5f, areaOverride.z};
        ring.color = color;
        ring.size = critical ? 28.0f : 22.0f;
        ring.lifeSec = 0.55f;
        ring.kind = VfxKind::AreaRing;
        ring.significance = sig;
        TrySpawnParticle(ring);
    }

    for (const net::AttackDamageEntry& dmg : damages)
    {
        const core::Vec3 hitPos = ResolveEntityPos(store, dmg.dstSerial, primaryTargetPos);
        const VfxSignificance hitSig = ClassifySignificance(attackerSerial, dmg.dstSerial, hitPos);

        ActiveVfxParticle burst;
        burst.position = {hitPos.x, hitPos.y + 10.0f, hitPos.z};
        burst.velocity = {0.0f, 8.0f, 0.0f};
        burst.color = critical ? std::array<float, 4>{1.0f, 0.9f, 0.3f, 1.0f} : color;
        burst.size = critical ? 16.0f : 11.0f;
        burst.lifeSec = 0.35f;
        burst.kind = VfxKind::HitBurst;
        burst.significance = hitSig;
        TrySpawnParticle(burst);

        ActiveVfxParticle light;
        light.position = {hitPos.x, hitPos.y + 0.8f, hitPos.z};
        light.color = {color[0], color[1], color[2], 0.65f};
        light.size = critical ? 24.0f : 18.0f;
        light.lifeSec = 0.30f;
        light.kind = VfxKind::GroundLight;
        light.significance = hitSig;
        TrySpawnGroundLight(light);

        if (hitSig <= VfxSignificance::NearCamera)
        {
            TrySpawnDamagePopup({hitPos.x, hitPos.y + 18.0f, hitPos.z}, dmg.damage, critical);
        }
    }
}

void CombatSystem::OnAttackGen(const net::AttackGenResult& ev, const EntityStore& store)
{
    const bool isRanged = ev.bulletIndex != 0xFFFFu && ev.bulletIndex != 0;
    const std::array<float, 4> color =
        ev.critical ? std::array<float, 4>{1.0f, 0.85f, 0.25f, 1.0f} : std::array<float, 4>{1.0f, 0.45f, 0.15f, 1.0f};
    EnqueueAttackVfx(ev.attackerSerial, isRanged ? VfxKind::Projectile : VfxKind::HitBurst, color, ev.critical, {},
                     false, ev.damages, store);
}

void CombatSystem::OnAttackSkill(const net::AttackSkillResult& ev, const EntityStore& store)
{
    const core::Vec3 area{ev.targetX, cameraPos_.y, ev.targetZ};
    const std::array<float, 4> color{0.25f, 0.78f, 1.0f, 1.0f};
    EnqueueAttackVfx(ev.attackerSerial, VfxKind::Projectile, color, ev.critical, area, true, ev.damages, store);
    if (!nativeEffects_.empty())
    {
        const core::Vec3 origin = ResolveEntityPos(store, ev.attackerSerial, cameraPos_);
        const std::uint32_t tgtSerial = ev.damages.empty() ? 0u : ev.damages.front().dstSerial;
        const core::Vec3 tgtPos = ResolveEntityPos(store, tgtSerial, area);
        EmitNativeEffect(ev.skillIndex, origin, tgtPos, ev.attackerSerial, tgtSerial);
    }
}

void CombatSystem::OnAttackForce(const net::AttackForceResult& ev, const EntityStore& store)
{
    const core::Vec3 area{ev.areaX, cameraPos_.y, ev.areaZ};
    const std::array<float, 4> color{0.85f, 0.32f, 1.0f, 1.0f};
    EnqueueAttackVfx(ev.attackerSerial, VfxKind::Projectile, color, ev.critical, area, true, ev.damages, store);
    if (!nativeEffects_.empty())
    {
        const core::Vec3 origin = ResolveEntityPos(store, ev.attackerSerial, cameraPos_);
        const std::uint32_t tgtSerial = ev.damages.empty() ? 0u : ev.damages.front().dstSerial;
        const core::Vec3 tgtPos = ResolveEntityPos(store, tgtSerial, area);
        EmitNativeEffect(ev.forceIndex, origin, tgtPos, ev.attackerSerial, tgtSerial);
    }
}

void CombatSystem::OnActorDie(std::uint32_t serial, EntityStore& store)
{
    EntityId id = store.FindBySerial(EntityKind::Player, serial);
    if (!id.IsValid())
    {
        id = store.FindBySerial(EntityKind::Monster, serial);
    }
    if (id.IsValid())
    {
        const std::uint32_t dense = store.DenseIndexOf(id);
        if (dense < store.Count())
        {
            EntityColumns cols = store.Columns();
            cols.flags[dense] &= ~(EntityFlag::Alive | EntityFlag::Moving);
            cols.flags[dense] |= EntityFlag::Corpse;
            cols.animState[dense] = 3u;
        }
        if (selectedTarget_ == id || selectedTargetSerial_ == serial)
        {
            selectedTarget_ = {};
            selectedTargetSerial_ = 0;
            autoAttack_ = false;
        }
    }
}

void CombatSystem::OnBuffEvent(const net::BuffStateEvent& ev)
{
    if (ev.active)
    {
        for (ActiveBuffEntry& b : buffs_)
        {
            if (b.effectCode == ev.effectCode && b.effectIndex == ev.effectIndex && b.actorSerial == ev.actorSerial)
            {
                b.remainingSec = static_cast<float>(ev.leftTimeSec);
                return;
            }
        }
        buffs_.push_back(
            ActiveBuffEntry{ev.effectCode, ev.effectIndex, static_cast<float>(ev.leftTimeSec), ev.actorSerial});
    }
    else
    {
        const std::uint16_t rawIdx = static_cast<std::uint16_t>(ev.effectIndex & 0x0FFFu);
        buffs_.erase(std::remove_if(buffs_.begin(), buffs_.end(),
                                    [&](const ActiveBuffEntry& b)
                                    { return b.effectIndex == ev.effectIndex || b.effectIndex == rawIdx; }),
                     buffs_.end());
    }
}

void CombatSystem::RegisterNativeEffect(NativeEffectDef def)
{
    nativeEffects_[def.effectId] = std::move(def);
}

std::size_t CombatSystem::LoadNativeEffectsFromInstall(const std::filesystem::path& clientRoot)
{
    std::error_code ec;
    const std::filesystem::path chefPath = clientRoot / "Chef" / "EffectFileList.txt";
    const std::filesystem::path effectPath = clientRoot / "Effect" / "EffectFileList.txt";
    const std::filesystem::path listPath = std::filesystem::exists(chefPath, ec) ? chefPath : effectPath;
    const auto listBytes = core::ReadFile(listPath);
    if (!listBytes)
    {
        return nativeEffects_.size();
    }
    const auto list = assets::ParseEffectFileListTxt(listBytes.Value());
    if (!list)
    {
        return nativeEffects_.size();
    }

    auto classifyTint = [](std::string_view lowerName, std::array<float, 4>& outTint, bool& outRibbon)
    {
        if (lowerName.find("fire") != std::string_view::npos || lowerName.find("flame") != std::string_view::npos ||
            lowerName.find("magma") != std::string_view::npos)
        {
            outTint = {1.0f, 0.42f, 0.12f, 0.95f};
        }
        else if (lowerName.find("ice") != std::string_view::npos || lowerName.find("cold") != std::string_view::npos ||
                 lowerName.find("water") != std::string_view::npos)
        {
            outTint = {0.25f, 0.80f, 1.0f, 0.95f};
        }
        else if (lowerName.find("heal") != std::string_view::npos || lowerName.find("holy") != std::string_view::npos ||
                 lowerName.find("light") != std::string_view::npos)
        {
            outTint = {1.0f, 0.92f, 0.45f, 0.95f};
        }
        else if (lowerName.find("dark") != std::string_view::npos || lowerName.find("curse") != std::string_view::npos ||
                 lowerName.find("poison") != std::string_view::npos)
        {
            outTint = {0.72f, 0.25f, 0.95f, 0.95f};
        }
        else
        {
            outTint = {0.35f, 0.78f, 1.0f, 0.95f};
        }
        if (lowerName.find("beam") != std::string_view::npos || lowerName.find("laser") != std::string_view::npos ||
            lowerName.find("ribbon") != std::string_view::npos || lowerName.find("sword") != std::string_view::npos)
        {
            outRibbon = true;
        }
    };

    std::size_t parsedEffDetails = 0;
    for (const assets::EffectFileListEntry& entry : list.Value())
    {
        NativeEffectDef def{};
        def.effectId = entry.id;
        def.name = entry.path;

        std::string rel = entry.path;
        std::replace(rel.begin(), rel.end(), '\\', '/');
        if (rel.starts_with("./")) rel.erase(0, 2);
        while (!rel.empty() && rel.front() == '/') rel.erase(0, 1);

        const std::string lowerPath = core::ToLowerAscii(rel);
        classifyTint(lowerPath, def.tint, def.emitRibbon);
        def.emitGroundLight = (entry.flag != 0u);

        if (parsedEffDetails < 128u && lowerPath.ends_with(".eff"))
        {
            const std::filesystem::path fullPath = clientRoot / rel;
            if (auto bytes = core::ReadFile(fullPath); bytes)
            {
                if (auto eff = assets::ParseEffFile(bytes.Value()); eff)
                {
                    ++parsedEffDetails;
                    const std::size_t recCount = eff.Value().records.size();
                    def.burstCount = static_cast<std::uint8_t>(std::clamp<std::size_t>(recCount * 2u, 2u, 10u));
                    def.size = 10.0f + static_cast<float>(std::min<std::size_t>(recCount, 8u)) * 1.5f;
                    def.emitGroundLight = recCount >= 2u;
                    if (!eff.Value().records.empty())
                    {
                        const std::string texLower = core::ToLowerAscii(eff.Value().records.front().texture0);
                        classifyTint(texLower, def.tint, def.emitRibbon);
                    }
                }
            }
        }
        nativeEffects_.try_emplace(def.effectId, std::move(def));
    }
    return nativeEffects_.size();
}

void CombatSystem::EmitNativeEffect(std::uint32_t effectId, const core::Vec3& origin, const core::Vec3& target,
                                    std::uint32_t attackerSerial, std::uint32_t targetSerial)
{
    const auto it = nativeEffects_.find(effectId);
    if (it == nativeEffects_.end())
    {
        return;
    }
    const NativeEffectDef& def = it->second;
    const VfxSignificance sig = ClassifySignificance(attackerSerial, targetSerial, target);
    if (sig == VfxSignificance::Culled)
    {
        ++totalCulledByDistance_;
        return;
    }

    const std::uint8_t count = std::max<std::uint8_t>(1u, std::min<std::uint8_t>(def.burstCount, 12u));
    for (std::uint8_t i = 0; i < count; ++i)
    {
        const float angle = static_cast<float>(i) * (6.2831853f / static_cast<float>(count));
        ActiveVfxParticle p{};
        p.position = {target.x + std::cos(angle) * 2.5f, target.y + 8.0f, target.z + std::sin(angle) * 2.5f};
        p.velocity = {std::cos(angle) * 14.0f, 8.0f + static_cast<float>(i % 3u) * 4.0f, std::sin(angle) * 14.0f};
        p.color = def.tint;
        p.size = def.size;
        p.lifeSec = def.lifeSec;
        p.kind = (i == 0u && def.primaryKind == VfxKind::AreaRing) ? VfxKind::AreaRing : def.primaryKind;
        p.significance = sig;
        TrySpawnParticle(p);
    }

    if (def.emitRibbon)
    {
        constexpr int kRibbonSegments = 5;
        for (int s = 0; s < kRibbonSegments; ++s)
        {
            const float t = static_cast<float>(s) / static_cast<float>(kRibbonSegments - 1);
            ActiveVfxParticle r{};
            r.position = {origin.x + (target.x - origin.x) * t, origin.y + (target.y - origin.y) * t + 10.0f,
                          origin.z + (target.z - origin.z) * t};
            r.color = def.tint;
            r.size = def.size * 0.9f;
            r.lifeSec = def.lifeSec * 0.75f;
            r.kind = VfxKind::Ribbon;
            r.significance = sig;
            TrySpawnParticle(r);
        }
    }

    if (def.emitGroundLight)
    {
        ActiveVfxParticle light{};
        light.position = {target.x, target.y + 0.8f, target.z};
        light.color = {def.tint[0], def.tint[1], def.tint[2], 0.65f};
        light.size = def.size * 1.8f;
        light.lifeSec = def.lifeSec;
        light.kind = VfxKind::GroundLight;
        light.significance = sig;
        TrySpawnGroundLight(light);
    }

    for (const auto& [delaySec, childId] : def.childSpawns)
    {
        if (scheduledSpawns_.size() < 256u && childId != effectId)
        {
            scheduledSpawns_.push_back(
                ScheduledEffectSpawn{delaySec, childId, origin, target, attackerSerial, targetSerial});
        }
    }
}

void CombatSystem::NotifyCounterAttack(std::uint32_t attackerSerial, std::uint32_t targetSerial,
                                         const EntityStore& store)
{
    ++counterAttackCount_;
    const core::Vec3 origin = ResolveEntityPos(store, attackerSerial, cameraPos_);
    const core::Vec3 target = ResolveEntityPos(store, targetSerial, origin);
    const VfxSignificance sig = ClassifySignificance(attackerSerial, targetSerial, target);
    if (sig != VfxSignificance::Culled)
    {
        ActiveVfxParticle p{};
        p.position = {target.x, target.y + 10.0f, target.z};
        p.velocity = {0.0f, 12.0f, 0.0f};
        p.color = {1.0f, 0.85f, 0.25f, 1.0f};
        p.size = 4.0f;
        p.lifeSec = 0.45f;
        p.kind = VfxKind::HitBurst;
        p.significance = sig;
        TrySpawnParticle(p);
    }
}

void CombatSystem::ClearActorBuffs(std::uint32_t actorSerial)
{
    buffs_.erase(
        std::remove_if(buffs_.begin(), buffs_.end(),
                       [actorSerial](const ActiveBuffEntry& b)
                       { return actorSerial == 0u || b.actorSerial == actorSerial; }),
        buffs_.end());
}

void CombatSystem::Step(float dtSeconds)
{
    spawnsThisFrame_ = 0;
    if (dtSeconds <= 0.0f)
    {
        return;
    }

    if (cast_.active)
    {
        cast_.elapsedSec += dtSeconds;
        if (cast_.elapsedSec >= cast_.durationSec)
        {
            cast_.active = false;
            cast_.elapsedSec = cast_.durationSec;
        }
    }

    for (auto it = cooldowns_.begin(); it != cooldowns_.end();)
    {
        it->second -= dtSeconds;
        if (it->second <= 0.0f)
        {
            it = cooldowns_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    for (std::size_t i = 0; i < buffs_.size();)
    {
        buffs_[i].remainingSec -= dtSeconds;
        if (buffs_[i].remainingSec <= 0.0f)
        {
            buffs_[i] = buffs_.back();
            buffs_.pop_back();
        }
        else
        {
            ++i;
        }
    }

    StepAndCompact(particles_, dtSeconds,
                   [](ActiveVfxParticle& p, float dt)
                   {
                       p.position.x += p.velocity.x * dt;
                       p.position.y += p.velocity.y * dt;
                       p.position.z += p.velocity.z * dt;
                   });
    StepAndCompact(groundLights_, dtSeconds, [](ActiveVfxParticle&, float) {});
    StepAndCompact(damagePopups_, dtSeconds,
                   [](FloatingDamagePopup& d, float dt) { d.worldPos.y += 14.0f * dt; });

    for (std::size_t i = 0; i < scheduledSpawns_.size();)
    {
        scheduledSpawns_[i].remainingSec -= dtSeconds;
        if (scheduledSpawns_[i].remainingSec <= 0.0f)
        {
            const ScheduledEffectSpawn sp = scheduledSpawns_[i];
            scheduledSpawns_[i] = scheduledSpawns_.back();
            scheduledSpawns_.pop_back();
            EmitNativeEffect(sp.effectId, sp.origin, sp.target, sp.attackerSerial, sp.targetSerial);
        }
        else
        {
            ++i;
        }
    }
}

void CombatSystem::Clear() noexcept
{
    selectedTarget_ = {};
    selectedTargetSerial_ = 0;
    autoAttack_ = false;
    cast_ = {};
    cooldowns_.clear();
    buffs_.clear();
    recentTabHistory_.clear();
    particles_.clear();
    groundLights_.clear();
    damagePopups_.clear();
    scheduledSpawns_.clear();
    spawnsThisFrame_ = 0;
}

VfxTelemetry CombatSystem::Telemetry() const noexcept
{
    return VfxTelemetry{totalSpawned_,
                        totalCulledByDistance_,
                        totalCulledByBudget_,
                        static_cast<std::uint32_t>(particles_.size()),
                        static_cast<std::uint32_t>(groundLights_.size()),
                        static_cast<std::uint32_t>(damagePopups_.size())};
}
} // namespace synaptix::world
