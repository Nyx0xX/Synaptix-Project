#pragma once

#include "world/RpgSystems.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace synaptix::world
{
enum class PotionCooldownGroup : std::uint8_t
{
    HpPotion = 0,
    FpPotion = 1,
    SpPotion = 2,
    CurePotion = 3,
    BoosterPotion = 4,
    Count = 5
};

struct ActorControlFlags
{
    bool stunned = false;
    float stunSec = 0.0f;
    bool frozen = false;
    float frozenSec = 0.0f;
    bool stiff = false;
    float stiffSec = 0.0f;
    bool stealth = false;
    float stealthSec = 0.0f;
    float hitFlashTimerSec = 0.0f;

    [[nodiscard]] bool CanMove() const noexcept { return !stunned && !frozen && !stiff; }
    [[nodiscard]] bool CanAttack() const noexcept { return !stunned && !frozen && !stiff; }
};

struct RepairCostPreview
{
    std::uint8_t brokenSlotCount = 0;
    std::uint32_t missingDurabilityTotal = 0;
    std::uint64_t totalDalantCost = 0;
};

struct LcbCommanderBonusState
{
    bool commanderActive = false;
    std::string patriarchName;
    std::array<std::string, 4> archons;
    std::array<std::string, 4> subLeaders;
    std::uint64_t raceTaxPool = 0;
    std::uint8_t raceBonusPercent = 0;
    bool pcBangActive = false;
    std::uint32_t pcBangRemainSec = 0;
    std::uint8_t fatigueStage = 0; // 0=Normal, 1=Tired, 2=Exhausted
    std::uint32_t restHours = 0;
    std::uint32_t playTimeSec = 0;
    float expMultiplier = 1.0f;
    float dropMultiplier = 1.0f;
};

// Authoritative Wave-5 gameplay parity systems:
// - Actor CC / Stealth / Hit-Flash timers & movement/attack gating
// - Independent RF 4.15 potion cooldown groups, durability decay/break/repair preview, ammo tracking
// - LCB / Race Commander / PC-Bang / Fatigue bonus multiplier state
class WorldWave5Parity
{
public:
    static constexpr std::size_t kPotionGroupCount = static_cast<std::size_t>(PotionCooldownGroup::Count);
    static constexpr std::size_t kBulletSlotCount = 3;

    WorldWave5Parity() noexcept = default;

    // 1. Crowd-control, stealth & hit-flash
    void SetActorCrowdControl(std::uint32_t actorSerial, bool stunned, float stunSec, bool frozen, float frozenSec,
                              bool stiff, float stiffSec);
    void ApplyStiffLock(std::uint32_t actorSerial, bool locked, float durationSec = 0.6f);
    void SetActorStealth(std::uint32_t actorSerial, bool stealth, float durationSec = 0.0f);
    void TriggerHitFlash(std::uint32_t actorSerial, float durationSec = 0.18f);
    void ClearActorFlags(std::uint32_t actorSerial) noexcept;
    [[nodiscard]] ActorControlFlags GetActorFlags(std::uint32_t actorSerial) const noexcept;
    [[nodiscard]] bool CanActorMove(std::uint32_t actorSerial) const noexcept;
    [[nodiscard]] bool CanActorAttack(std::uint32_t actorSerial) const noexcept;
    [[nodiscard]] std::uint8_t WeaponBreakMask() const noexcept { return weaponBreakMask_; }

    // 2. Independent Potion Cooldowns, Equipment Durability & Repair Preview, Ammo Consumption
    void SetDefaultPotionCooldown(PotionCooldownGroup group, float cooldownSec) noexcept;
    [[nodiscard]] bool CanUsePotion(PotionCooldownGroup group) const noexcept;
    bool TryUsePotion(PotionCooldownGroup group, float overrideCooldownSec = -1.0f) noexcept;
    [[nodiscard]] float PotionCooldownRemaining(PotionCooldownGroup group) const noexcept;
    void ResetPotionCooldowns() noexcept;

    bool DecayEquipmentDurability(RpgSystems& rpg, std::uint8_t equipSlot, std::uint32_t lossAmount,
                                  std::uint32_t* outRemaining = nullptr) noexcept;
    void SetWeaponDurabilityFromNet(RpgSystems* rpg, std::uint8_t attPart, std::uint32_t durability) noexcept;
    [[nodiscard]] bool IsEquipmentBroken(const RpgSystems& rpg, std::uint8_t equipSlot) const noexcept;
    [[nodiscard]] static RepairCostPreview ComputeRepairCostPreview(const RpgSystems& rpg,
                                                                    std::uint64_t dalantPerPoint = 10u) noexcept;

    void SetBulletCount(std::uint8_t bulletSlot, std::uint32_t count) noexcept;
    [[nodiscard]] std::uint32_t BulletCount(std::uint8_t bulletSlot) const noexcept;
    [[nodiscard]] bool CanConsumeAmmo(std::uint8_t bulletSlot, std::uint32_t amount = 1u) const noexcept;
    bool ConsumeAmmo(std::uint8_t bulletSlot, std::uint32_t amount = 1u) noexcept;

    // 3. LCB / Race Commander / PC-Bang / Fatigue Bonus State
    void ApplyRaceCouncil(const std::array<std::string, 13>& councilNames);
    void ApplyTaxPool(std::uint64_t taxPool) noexcept;
    void SetRaceCommanderActive(bool active, std::uint8_t bonusPercent = 0) noexcept;
    void SetPcBangBonus(bool active, std::uint32_t remainSec) noexcept;
    void SetFatigueState(std::uint8_t stage, std::uint32_t restHours, std::uint32_t playTimeSec) noexcept;
    [[nodiscard]] const LcbCommanderBonusState& BonusState() const noexcept { return bonusState_; }

    void Step(float dtSeconds);

private:
    void RecomputeBonusMultipliers() noexcept;
    void PruneIdleActors() noexcept;

    std::unordered_map<std::uint32_t, ActorControlFlags> actorFlags_;
    std::array<float, kPotionGroupCount> defaultCooldowns_{1.0f, 1.0f, 1.0f, 2.0f, 5.0f};
    std::array<float, kPotionGroupCount> cooldownRemaining_{};
    std::array<std::uint32_t, kBulletSlotCount> bulletCounts_{};
    std::uint8_t weaponBreakMask_ = 0;
    LcbCommanderBonusState bonusState_{};
};
} // namespace synaptix::world
