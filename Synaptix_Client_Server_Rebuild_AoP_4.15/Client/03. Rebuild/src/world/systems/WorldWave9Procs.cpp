#include "world/WorldWave9Systems.h"

#include <algorithm>

namespace synaptix::world
{
// ---------------------------------------------------------------------------
// 8A. CTrap stealth visibility & 30s active timeout (sub_45BE60/45C580/45C600)
// ---------------------------------------------------------------------------
void TrapRuntimeState::Step(std::uint32_t dtMs, std::uint8_t ownerFactionOverride) noexcept
{
    if (activeDetonateTimer)
    {
        detonateElapsedMs += dtMs;
        if (detonateElapsedMs >= 0x7530u) // 30000 ms (sub_45C580 .c:181418)
        {
            activeDetonateTimer = false;
            detonateElapsedMs = 0u;
        }
    }

    const bool visibleToLocal = ownerOwnedOrParty || localHasDetector;
    visualState = visibleToLocal ? TrapStealthState::Detected : TrapStealthState::Hidden;

    if (visualState == TrapStealthState::Detected)
    {
        attachedVfxId = ownerOwnedOrParty ? 0xF0A31000u : 0xF0A31001u; // sub_45BE60 (.c:181219/181228)
    }
    else
    {
        attachedVfxId = 0u;
    }

    if (ownerFactionOverride == 18u)
    {
        visualState = TrapStealthState::VariantBellato;
        attachedVfxId = 301400449u;
    }
    else if (ownerFactionOverride == 19u)
    {
        visualState = TrapStealthState::VariantCora;
        attachedVfxId = 301531522u;
    }
    else if (ownerFactionOverride == 20u)
    {
        visualState = TrapStealthState::VariantAccretia;
        attachedVfxId = 301203843u;
    }
}

std::int32_t TrapRuntimeState::MapActionToAnimSlot(std::uint32_t actionId) noexcept
{
    struct MapEntry
    {
        std::uint32_t actionId;
        std::int32_t slot;
    };
    static constexpr MapEntry kLut[] = {
        {0x50000000u, 0},
        {0x80000000u, 1},
        {0x60000000u, 2},
        {0x60000001u, 3},
        {0x60000005u, 4},
        {0x20000001u, 5},
        {0x90000005u, 8},
        {0x90000006u, 9},
        {0x20000000u, 12},
        {0x60000006u, 13},
    };
    for (const auto& entry : kLut)
    {
        if (entry.actionId == actionId)
        {
            return entry.slot;
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// 8B. CCrystal state & EFF binding (sub_45E210 / sub_45E2E0 / sub_45E380 / sub_45E450)
// ---------------------------------------------------------------------------
void CrystalRuntimeState::UpdateFromFlags(bool activeFlag, bool chipFlag) noexcept
{
    if (activeFlag && chipFlag)
    {
        visualState = CrystalVisualState::On;
    }
    else if (!activeFlag && chipFlag)
    {
        visualState = CrystalVisualState::Chip;
    }
    else
    {
        visualState = CrystalVisualState::Off;
    }
}

void CrystalRuntimeState::SetServerState(std::uint8_t flag) noexcept
{
    serverFlag = flag;
    if (flag == 0u)
    {
        visualState = CrystalVisualState::Off;
        actionState = 0x50000000u; // sub_45E380 (.c:182481)
    }
}

std::string_view CrystalRuntimeState::ActiveEffectPath() const noexcept
{
    switch (visualState)
    {
    case CrystalVisualState::Off:
        return ".\\CHEF\\EFF\\CRYSTAL\\CRYSTALOFF.EFF";
    case CrystalVisualState::Chip:
        return ".\\CHEF\\EFF\\CRYSTAL\\CRYSTALCHIP.EFF";
    case CrystalVisualState::On:
        return ".\\CHEF\\EFF\\CRYSTAL\\CRYSTALON.EFF";
    }
    return ".\\CHEF\\EFF\\CRYSTAL\\CRYSTALOFF.EFF";
}

// ---------------------------------------------------------------------------
// 8C. CUnitProc 7-slot mech & aura sync (sub_457A00 / sub_457B40 / sub_457F10)
// ---------------------------------------------------------------------------
void UnitProcRuntime::SetPartActive(std::size_t slot, bool active, std::uint32_t meshId) noexcept
{
    if (slot < kUnitPartSlotCount)
    {
        parts_[slot].active = active;
        parts_[slot].meshId = meshId;
    }
}

void UnitProcRuntime::SetPositionAndYaw(const core::Vec3& pos, float yaw, float animRate) noexcept
{
    position_ = pos;
    yaw_ = yaw;
    animRate_ = animRate;
}

void UnitProcRuntime::StepEffects(std::uint8_t siegeMode, std::uint8_t raceCode, std::uint32_t thrusterTier,
                                  std::uint32_t shoulderTier) noexcept
{
    if (siegeMode == 0u)
    {
        combatAuraVfxId_ = 0u;
    }
    else if (raceCode == 7u)
    {
        combatAuraVfxId_ = 301400432u; // sub_457F10 (.c:179014)
    }
    else if (raceCode == 8u)
    {
        combatAuraVfxId_ = 301531504u;
    }
    else
    {
        combatAuraVfxId_ = 301203824u;
    }

    thrusterVfxId_ = (thrusterTier >= 1u && thrusterTier <= 4u) ? (1496420351u + thrusterTier) : 0u;
    shoulderVfxId_ = (shoulderTier >= 1u && shoulderTier <= 4u) ? (1496420355u + shoulderTier) : 0u;
}

std::size_t UnitProcRuntime::ActivePartCount() const noexcept
{
    std::size_t count = 0u;
    for (const PartSlot& p : parts_)
    {
        if (p.active && p.meshId != 0u)
        {
            ++count;
        }
    }
    return count;
}

// ---------------------------------------------------------------------------
// 8D. CPlayerProc 11-slot visual, unit-link aura, Bip01 Spine1 recoil (sub_453F90..454800)
// ---------------------------------------------------------------------------
void PlayerProcRuntime::SetPartActive(std::size_t slot, bool active, std::uint32_t meshId,
                                      bool combatWeaponMode) noexcept
{
    if (slot < kPlayerPartSlotCount)
    {
        parts_[slot].active = active;
        parts_[slot].meshId = meshId;
        parts_[slot].weaponDrawMode = (slot == 6u || slot == 7u) ? combatWeaponMode : false;
    }
}

bool PlayerProcRuntime::ShouldRenderSlot(std::size_t slot, bool isRidingUnit, bool showCloak) const noexcept
{
    if (slot >= kPlayerPartSlotCount)
    {
        return false;
    }
    if (isRidingUnit && slot == 9u && !showCloak)
    {
        return false; // sub_454450 (.c:177021)
    }
    return parts_[slot].active && parts_[slot].meshId != 0u;
}

std::int32_t PlayerProcRuntime::ResolveCockpitLinkVfxId(std::uint32_t mountTier,
                                                        std::uint8_t raceOrGender) const noexcept
{
    if (mountTier < 1u || mountTier > 4u || raceOrGender > 7u)
    {
        return 0;
    }
    // sub_454800 (.c:177153..177250): contiguous -400502784 + 4 * (raceOrGender % 4) + (mountTier - 1)
    const std::int32_t base = -400502784 + 4 * static_cast<std::int32_t>(raceOrGender % 4u);
    return base + static_cast<std::int32_t>(mountTier - 1u);
}

float PlayerProcRuntime::ComputeRecoilPitchDeg(float hitTimerSec) const noexcept
{
    if (hitTimerSec <= 0.0f)
    {
        return 0.0f;
    }
    // sub_454800 (.c:177315): ramps linearly over 0.2s up to -30 deg on Bip01 Spine1
    const float ratio = std::min(hitTimerSec / 0.2f, 1.0f);
    return -30.0f * ratio;
}

std::size_t PlayerProcRuntime::ActiveRenderedCount(bool isRidingUnit, bool showCloak) const noexcept
{
    std::size_t count = 0u;
    for (std::size_t i = 0u; i < kPlayerPartSlotCount; ++i)
    {
        if (ShouldRenderSlot(i, isRidingUnit, showCloak))
        {
            ++count;
        }
    }
    return count;
}

bool PlayerProcRuntime::WeaponDrawFlag(std::size_t slot) const noexcept
{
    return (slot < kPlayerPartSlotCount) && parts_[slot].weaponDrawMode;
}
} // namespace synaptix::world
