#include "world/WorldWave11Actors.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synaptix::world
{
namespace
{
// Native IDA static lookup tables from .rdata:
// byte_A9BEEC (5x5 + 3 pad, .c:36744): raceClass 0..4 -> anim nibble0 search order
constexpr std::array<std::array<std::uint8_t, 5>, 5> kAnimNibble0SearchOrder{{
    {{0x0Au, 0x09u, 0x05u, 0x07u, 0x00u}},
    {{0x0Au, 0x09u, 0x06u, 0x07u, 0x01u}},
    {{0x0Au, 0x09u, 0x05u, 0x08u, 0x02u}},
    {{0x0Au, 0x09u, 0x06u, 0x08u, 0x03u}},
    {{0x0Au, 0x04u, 0x04u, 0x04u, 0x04u}},
}};

// byte_A9BF08 (.c:36775 / .asm): gender 0..1 -> {2, 0}, {2, 1}
constexpr std::array<std::array<std::uint8_t, 2>, 2> kAnimGenderSearchOrder{{
    {{2u, 0u}},
    {{2u, 1u}},
}};

// byte_A9BF0C (.c:36776 / .asm): heightClass 0..2 -> {0, 1}, {1, 1}, {2, 1}
constexpr std::array<std::array<std::uint8_t, 2>, 3> kAnimHeightSearchOrder{{
    {{0u, 1u}},
    {{1u, 1u}},
    {{2u, 1u}},
}};

// byte_A9BF60 (.c:36777 / .asm): unit gender 0..1 -> {2, 0}, {2, 1}
constexpr std::array<std::array<std::uint8_t, 2>, 2> kUnitGenderSearchOrder{{
    {{2u, 0u}},
    {{2u, 1u}},
}};

// flt_A9BECC & flt_A9BEDC (.c:36742-36743)
constexpr std::array<float, 4> kSkillSpeedByTier42{42.0f, 56.0f, 70.0f, 84.0f};
constexpr std::array<float, 4> kSkillSpeedByTier15{15.0f, 30.0f, 45.0f, 60.0f};

// sub_00455830 (.c:177790): encodes player attack/action VFX id
[[nodiscard]] constexpr std::uint32_t EncodePlayerVfxId(
    std::uint8_t raceCode, std::uint32_t subNibble, std::uint32_t codeIndex) noexcept
{
    return (static_cast<std::uint32_t>(raceCode) << 16) | (subNibble << 12) | (16u * codeIndex);
}

// sub_00455880 (.c:177796): encodes weapon/innate VFX id
[[nodiscard]] constexpr std::uint32_t EncodeWeaponVfxId(
    std::uint32_t code, std::uint32_t subMode, std::uint32_t subVal) noexcept
{
    return (code & 0xFFFFFF00u) | (16u * subMode) | (subVal & 0xFFu);
}

// sub_00466260 (.c:186773)
[[nodiscard]] std::uint8_t ComputeClampedSkillLevel(const SkillWeaponItemContext& item) noexcept
{
    if (item.isNeutralAnim)
    {
        return 1u;
    }
    const unsigned sum = static_cast<unsigned>(item.baseLevel) + static_cast<unsigned>(item.bonusLevel);
    return static_cast<std::uint8_t>(std::min(sum, 7u));
}

// sub_00454DE0 (.c:177380)
[[nodiscard]] bool ShouldResetPlayerSlot(const PlayerProcState& proc, std::size_t slotIndex) noexcept
{
    const VisualEquipSlotState& slot = proc.slots[slotIndex];
    if (slot.hasMesh)
    {
        return true;
    }
    if (proc.isSpecialGuard && (slotIndex <= 4u || slotIndex == 9u))
    {
        // sub_454EE0 (.c:177414) returns 1 without marking slot for teardown
        return false;
    }
    return false;
}

// sub_00454E50 (.c:177395)
void DetachPlayerWeaponSlotVfx(PlayerProcState& proc, std::size_t slotIndex) noexcept
{
    if ((slotIndex == 6u || slotIndex == 7u) && proc.slots[slotIndex].occupied)
    {
        if (proc.hasAnimMesh && proc.slots[slotIndex].hasMesh)
        {
            ++proc.weaponTrailDetachedCount;
        }
    }
}

// sub_00456830 (.c:178339): action >> 28 == 10 animation search
[[nodiscard]] std::vector<std::uint32_t> GenerateAction10AnimCandidates(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId)
{
    std::vector<std::uint32_t> out;
    out.reserve(10u);
    const std::size_t rIdx = std::min<std::size_t>(raceClass, 4u);
    const std::size_t gIdx = std::min<std::size_t>(gender, 1u);
    for (std::size_t i = 0u; i < 5u; ++i)
    {
        const std::uint32_t nibble0 = static_cast<std::uint32_t>(kAnimNibble0SearchOrder[rIdx][i]) << 28;
        for (std::size_t j = 0u; j < 2u; ++j)
        {
            std::uint32_t id = nibble0;
            id |= static_cast<std::uint32_t>(kAnimGenderSearchOrder[gIdx][j]) << 24;
            id |= 0x300000u;
            id |= ((actionId & 0xFFFFu) << 8);
            id |= 0xF0u;
            out.push_back(id);
        }
    }
    return out;
}

// sub_004586C0 (.c:179282): unit VFX id encoder
[[nodiscard]] std::uint32_t EncodeUnitVfxId(
    const UnitProcState& unit, std::uint32_t actionId, std::uint32_t subMode) noexcept
{
    if (actionId == 0x20000001u)
    {
        if (unit.armSlotKind == 0u && unit.armSubType == 0u)
        {
            return 0xFFFFFFFFu;
        }
        const std::uint32_t armCode = (static_cast<std::uint32_t>(unit.armSlotKind) << 8) | unit.armSubType;
        return subMode | (16u * armCode);
    }
    return subMode | (unit.frameId << 20);
}
} // namespace

// ---------------------------------------------------------------------------
// sub_004546F0 (.c:177085) — CPlayerProc::ResetEquipSlotsAndMesh
// ---------------------------------------------------------------------------
std::size_t ResetPlayerProcEquipSlots(PlayerProcState& proc) noexcept
{
    std::size_t resetCount = 0u;
    for (std::size_t i = 0u; i < kPlayerVisualSlotCount; ++i)
    {
        if (ShouldResetPlayerSlot(proc, i))
        {
            if (i == 10u)
            {
                proc.slot10SpecialChecked = proc.slots[10].occupied;
            }
            DetachPlayerWeaponSlotVfx(proc, i);
            VisualEquipSlotState& slot = proc.slots[i];
            slot.renderable = false;
            slot.attachedToSkeleton = false;
            slot.itemId = 0xFFFFFFFFu;
            if (slot.hasMesh)
            {
                slot.boneMatricesSynced = true;
            }
            ++resetCount;
        }
    }
    ++proc.clearedAnimCount; // sub_7893A0
    return resetCount;
}

// ---------------------------------------------------------------------------
// sub_004552D0 (.c:177562) — CPlayerProc::BuildAttackVfxDesc
// ---------------------------------------------------------------------------
ActorVfxSpawnDesc BuildPlayerAttackVfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId, bool hasTarget,
    std::uint32_t targetSerial, std::uint8_t targetSubFlag) noexcept
{
    ActorVfxSpawnDesc desc{};
    desc.kind = 1u;
    switch (actionId)
    {
    case 0x60000000u: // 1610612736
        desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, (proc.raceCode == 4u) ? 1u : 0u);
        break;
    case 0x60000001u: // 1610612737
        desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 4u);
        break;
    case 0x60000005u: // 1610612741
        desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 5u);
        break;
    case 0x60000002u: // 1610612738
        desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 19u);
        break;
    case 0x60000006u: // 1610612742
        desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 24u);
        break;
    default:
        break;
    }

    if (hasTarget)
    {
        desc.targetSerial = targetSerial;
        desc.targetSubFlag = targetSubFlag;
    }
    return desc;
}

// ---------------------------------------------------------------------------
// sub_00455400 (.c:177605) — CPlayerProc::BuildRangeVfxDesc
// ---------------------------------------------------------------------------
ActorVfxSpawnDesc BuildPlayerRangeVfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId,
    std::uint32_t weaponCode, std::uint32_t weaponSubVal,
    std::uint32_t innateCode, std::uint32_t innateSubVal) noexcept
{
    ActorVfxSpawnDesc desc{};
    desc.kind = 8u;
    const bool hasSlot6Weapon = proc.slots[6].occupied;
    switch (actionId)
    {
    case 0x70000004u: // 1879048196
        desc.vfxId = hasSlot6Weapon ? EncodeWeaponVfxId(weaponCode, 3u, weaponSubVal) : 0xFFFFFFFFu;
        break;
    case 0x70000002u: // 1879048194
        desc.vfxId = EncodeWeaponVfxId(innateCode, 3u, innateSubVal);
        break;
    case 0x70000007u: // 1879048199
        desc.vfxId = EncodeWeaponVfxId(innateCode, 6u, innateSubVal);
        break;
    default:
        break;
    }
    return desc;
}

// ---------------------------------------------------------------------------
// sub_00455540 (.c:177667) — CPlayerProc::BuildAction9VfxDesc
// ---------------------------------------------------------------------------
ActorVfxSpawnDesc BuildPlayerAction9VfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId,
    std::uint32_t siegeCode, std::uint32_t siegeSubVal) noexcept
{
    ActorVfxSpawnDesc desc{};
    desc.kind = 1u;
    switch (actionId)
    {
    case 0x90000000u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 2u); break;
    case 0x90000003u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 8u); break;
    case 0x90000004u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 9u); break;
    case 0x90000005u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 10u); break;
    case 0x90000006u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 11u); break;
    case 0x90000007u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 12u); break;
    case 0x90000008u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 13u); break;
    case 0x90000009u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 14u); break;
    case 0x9000000Au: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 15u); break;
    case 0x9000000Cu:
    case 0x9000000Du:
    {
        desc.kind = 8u;
        const std::uint32_t subMode = actionId - 0x90000005u; // 7 or 8
        desc.vfxId = proc.slots[10].occupied ? EncodeWeaponVfxId(siegeCode, subMode, siegeSubVal) : 0xFFFFFFFFu;
        break;
    }
    case 0x9000000Fu: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 23u); break;
    case 0x90000010u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 25u); break;
    case 0x90000011u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 27u); break;
    case 0x90000012u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 28u); break;
    case 0x90000013u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 29u); break;
    default:
        break;
    }
    return desc;
}

// ---------------------------------------------------------------------------
// sub_00455740 (.c:177746) — CPlayerProc::BuildAction10VfxDesc
// ---------------------------------------------------------------------------
ActorVfxSpawnDesc BuildPlayerAction10VfxDesc(
    const PlayerProcState& proc, std::uint32_t actionId) noexcept
{
    ActorVfxSpawnDesc desc{};
    desc.kind = 1u;
    switch (actionId)
    {
    case 0xA0000070u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 20u); break;
    case 0xA0000071u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 21u); break;
    case 0xA0000072u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 22u); break;
    case 0xA0000073u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 26u); break;
    case 0xA0000074u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 32u); break;
    case 0xA0000075u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 31u); break;
    case 0xA0000076u: desc.vfxId = EncodePlayerVfxId(proc.raceCode, 0u, 33u); break;
    default:
        break;
    }
    return desc;
}

// ---------------------------------------------------------------------------
// sub_00455940 (.c:177816) — BuildForceVfxId
// ---------------------------------------------------------------------------
std::int32_t BuildForceVfxId(std::uint32_t actionId, const SkillWeaponItemContext& item) noexcept
{
    if (!item.valid)
    {
        return -1;
    }
    const std::int32_t base = 16 * static_cast<std::int32_t>(item.tableIndex);
    const std::int32_t lvl = static_cast<std::int32_t>(ComputeClampedSkillLevel(item));
    const std::int32_t tier = (lvl - 1) / 3;
    switch (actionId)
    {
    case 0x40000001u: // 1073741825
        return base | tier;
    case 0x40000002u: // 1073741826
        return base | (tier + 3);
    case 0x60000003u: // 1610612739
        return base | (tier + 6);
    default:
        return -1;
    }
}

// ---------------------------------------------------------------------------
// sub_00455A00 (.c:177834) — BuildSkillVfxId
// ---------------------------------------------------------------------------
std::int32_t BuildSkillVfxId(std::uint32_t actionId, const SkillWeaponItemContext& item) noexcept
{
    if (!item.valid)
    {
        return -1;
    }
    const std::int32_t base = static_cast<std::int32_t>(item.tableIndex) << 8;
    const std::int32_t lvl = static_cast<std::int32_t>(ComputeClampedSkillLevel(item));
    switch (actionId)
    {
    case 0x30000001u: // 805306369
        return base | (lvl - 1);
    case 0x30000002u: // 805306370
        return base | (lvl + 6);
    case 0x60000004u: // 1610612740
        return base | (lvl + 13);
    default:
        return -1;
    }
}

// ---------------------------------------------------------------------------
// sub_004562B0 (.c:178148) — ClassifyPlayerTargetHeight
// ---------------------------------------------------------------------------
std::uint8_t ClassifyPlayerTargetHeight(const PlayerTargetHeightContext& ctx) noexcept
{
    if (!ctx.hasTarget)
    {
        return 1u;
    }
    // sub_4563B0 (.c:178178)
    const float yDiff = ctx.selfY - ctx.targetY;
    const float v6 = ctx.selfHalfHeight * 0.5f;
    const float v5 = ctx.targetHalfHeight * 0.5f;
    const float deltaH = (v6 - ctx.targetPitchRatio * v5) + yDiff;

    // sub_456440 (.c:178203)
    const float dx = ctx.targetPos.x - ctx.selfPos.x;
    const float dy = ctx.targetPos.y - ctx.selfPos.y;
    const float dz = ctx.targetPos.z - ctx.selfPos.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const int threshold = static_cast<int>((dist / 30.0f + 1.0f) * 3.0f);

    if (static_cast<double>(deltaH) > static_cast<double>(threshold))
    {
        return 2u;
    }
    if (static_cast<double>(deltaH) < static_cast<double>(-threshold))
    {
        return 0u;
    }
    if (!ctx.targetIdleState0)
    {
        return 1u;
    }
    switch (ctx.selfAttackSubMode)
    {
    case 5u:
        return 0u;
    case 1u:
    case 3u:
        return 1u;
    case 2u:
    case 4u:
        return 2u;
    default:
        return 1u;
    }
}

// ---------------------------------------------------------------------------
// sub_00456490 (.c:178211) — BuildPlayerSkillAnimCode
// ---------------------------------------------------------------------------
std::uint32_t BuildPlayerSkillAnimCode(
    std::uint8_t raceClass, std::uint8_t gender, const SkillWeaponItemContext& skill) noexcept
{
    if (!skill.valid)
    {
        return 0u;
    }
    std::uint32_t code = (static_cast<std::uint32_t>(raceClass) << 8) | (16u * static_cast<std::uint32_t>(gender));
    if (skill.hasAttackElement)
    {
        const std::uint8_t subCls = skill.weaponSubClass;
        switch (skill.skillGroup)
        {
        case 0u:
        case 1u:
        case 2u:
        case 3u:
            if (subCls != 1u && subCls != 2u)
            {
                code |= 1u;
            }
            break;
        case 4u:
            code |= (subCls == 1u || subCls == 2u) ? 6u : 7u;
            break;
        case 5u:
        case 7u:
            code |= (subCls == 1u || subCls == 2u) ? 2u : 3u;
            break;
        case 6u:
            code |= (subCls == 1u || subCls == 2u) ? 4u : 5u;
            break;
        case 8u:
            code |= 8u;
            break;
        default:
            break;
        }
    }
    else
    {
        code |= 8u;
    }
    return code;
}

// ---------------------------------------------------------------------------
// sub_00456710 (.c:178305) — BuildPlayerForceAnimCandidate
// ---------------------------------------------------------------------------
std::int32_t BuildPlayerForceAnimCandidate(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId,
    const SkillWeaponItemContext& skill, bool useWeaponCode, std::uint32_t weaponCode) noexcept
{
    if (!skill.valid)
    {
        return -1;
    }
    std::uint32_t code = (static_cast<std::uint32_t>(raceClass) << 28) |
                         (static_cast<std::uint32_t>(skill.tableIndex) << 12);
    if (useWeaponCode)
    {
        if (weaponCode == 0xFFFFFFFFu)
        {
            return -1;
        }
        code |= ((weaponCode & 0xFF00u) >> 4);
    }
    else
    {
        code |= (16u * static_cast<std::uint32_t>(gender));
    }

    if (actionId == 0x40000002u) // 1073741826
    {
        return static_cast<std::int32_t>(code | skill.masterClass);
    }
    if (actionId == 0x60000003u) // 1610612739
    {
        return static_cast<std::int32_t>(code | (static_cast<std::uint32_t>(skill.masterClass) + 3u));
    }
    return -1;
}

// ---------------------------------------------------------------------------
// sub_00456660 (.c:178276) — BuildPlayerForceAnimCandidates
// ---------------------------------------------------------------------------
std::vector<std::int32_t> BuildPlayerForceAnimCandidates(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId,
    const SkillWeaponItemContext& skill, std::uint32_t weaponCode) noexcept
{
    const std::int32_t c0 = BuildPlayerForceAnimCandidate(raceClass, gender, actionId, skill, true, weaponCode);
    const std::int32_t c1 = BuildPlayerForceAnimCandidate(raceClass, gender, actionId, skill, false, weaponCode);
    const std::int32_t c2 = c0 | 0xFFF000;
    const std::int32_t c3 = c1 | 0xFFF000;
    return {c0, c1, c2, c3};
}

// ---------------------------------------------------------------------------
// sub_00456030 (.c:178066) / sub_004560C0 (.c:178087) /
// sub_00456160 (.c:178105) / sub_004561F0 (.c:178122)
// ---------------------------------------------------------------------------
std::vector<std::uint32_t> GeneratePlayerAnimCandidates(
    std::uint8_t raceClass, std::uint8_t gender, std::uint32_t actionId, std::uint32_t mode,
    std::uint8_t weaponTry0, std::uint8_t heightClass)
{
    std::vector<std::uint32_t> candidates;
    candidates.reserve(40u);
    const std::size_t rIdx = std::min<std::size_t>(raceClass, 4u);
    const std::size_t gIdx = std::min<std::size_t>(gender, 1u);
    const std::size_t hIdx = std::min<std::size_t>(heightClass, 2u);
    const std::array<std::uint8_t, 2> weaponTryPair{weaponTry0, 0xFFu};

    // sub_00456030: loop i=0..4 over byte_A9BEEC
    for (std::size_t i = 0u; i < 5u; ++i)
    {
        const std::uint32_t n0 = static_cast<std::uint32_t>(kAnimNibble0SearchOrder[rIdx][i]) << 28;
        // sub_004560C0: loop j=0..1 over byte_A9BF08
        for (std::size_t j = 0u; j < 2u; ++j)
        {
            const std::uint32_t n1 = n0 |
                                     (static_cast<std::uint32_t>(kAnimGenderSearchOrder[gIdx][j]) << 24) |
                                     ((mode & 0xFFu) << 16);
            // sub_00456160: loop k=0..1 over byte_BAAAB0
            for (std::size_t k = 0u; k < 2u; ++k)
            {
                const std::uint32_t n2 = n1 | (static_cast<std::uint32_t>(weaponTryPair[k]) << 8);
                // sub_004561F0: loop m=0..1 over height variant or 0xF0
                for (std::size_t m = 0u; m < 2u; ++m)
                {
                    const std::uint32_t low = (actionId == 0x20000001u)
                                                  ? (16u * static_cast<std::uint32_t>(kAnimHeightSearchOrder[hIdx][m]))
                                                  : 0xF0u;
                    candidates.push_back(n2 | low);
                }
            }
        }
    }
    return candidates;
}

// ---------------------------------------------------------------------------
// sub_00455EC0 (.c:178016) + sub_00455B90 (.c:177887) — ResolvePlayerProcActionAnim
// ---------------------------------------------------------------------------
PlayerProcAnimLookupResult ResolvePlayerProcActionAnim(
    const PlayerProcAnimLookupInput& input, std::span<const std::uint32_t> availableAnimIds)
{
    PlayerProcAnimLookupResult res{};
    if (input.actionId == 0xFFFFFFFFu)
    {
        return res;
    }

    // sub_00455B90 mode mapping
    std::uint32_t mode = 6u;
    const std::uint32_t a2 = input.actionId;
    if (a2 > 0x60000001u)
    {
        if (a2 > 0x70000004u)
        {
            if (a2 > 0x9000000Du)
            {
                if (a2 == 0x9000000Eu) // -1879048178
                {
                    return res;
                }
            }
            else
            {
                switch (a2)
                {
                case 0x9000000Du: mode = 18u; break;
                case 0x80000000u: mode = 9u; break;
                case 0x9000000Cu: mode = 17u; break;
                default: break;
                }
            }
        }
        else if (a2 == 0x70000004u)
        {
            mode = 5u;
        }
        else if (a2 == 0x70000001u)
        {
            mode = 4u;
        }
    }
    else if (a2 == 0x60000001u)
    {
        mode = 10u;
    }
    else
    {
        bool fallthroughIdle = false;
        if (a2 > 0x20000001u)
        {
            if (a2 == 0x50000000u)
            {
                mode = 8u;
            }
            else if (a2 == 0x50000001u)
            {
                mode = 9u;
            }
            else if (a2 == 0x50000002u)
            {
                fallthroughIdle = true;
            }
        }
        else if (a2 == 0x20000001u)
        {
            mode = 5u;
        }
        else if (a2 == 0x10000000u)
        {
            fallthroughIdle = true;
        }
        else if (a2 == 0x10000001u)
        {
            if (input.isClass4)
            {
                res.mode = 3u;
                res.candidateIds = GenerateAction10AnimCandidates(input.raceClass, input.gender, 0xA0000046u);
                for (const std::uint32_t c : res.candidateIds)
                {
                    if (std::find(availableAnimIds.begin(), availableAnimIds.end(), c) != availableAnimIds.end())
                    {
                        res.resolved = true;
                        res.resolvedAnimId = c;
                        return res;
                    }
                }
                res.resetMotionFlag = true;
                return res;
            }
            constexpr std::array<std::uint32_t, 15> kMoveModes{
                21u, 25u, 30u, 22u, 26u, 31u, 19u, 23u, 28u, 20u, 24u, 29u, 0u, 1u, 27u};
            const std::size_t idx = 3u * std::min<std::size_t>(input.subPoseMode, 4u) +
                                    std::min<std::size_t>(input.poseVariant, 2u);
            mode = kMoveModes[idx];
        }
        else if (a2 == 0x10000002u)
        {
            mode = 3u;
        }

        if (fallthroughIdle)
        {
            if (input.combatStance == 2u)
            {
                mode = 27u;
            }
            else
            {
                mode = input.hasAltWeaponPose ? 16u : 6u;
            }
        }
    }

    if ((a2 >> 28) == 10u)
    {
        mode = (a2 & 0x00FFFFFFu) + 48u;
    }
    res.mode = mode;

    // sub_00455EC0 (.c:178016)
    const std::uint32_t high = a2 >> 28;
    const auto findFirst = [&](std::span<const std::uint32_t> cands) -> bool
    {
        for (const std::uint32_t c : cands)
        {
            if (std::find(availableAnimIds.begin(), availableAnimIds.end(), c) != availableAnimIds.end())
            {
                res.resolved = true;
                res.resolvedAnimId = c;
                return true;
            }
        }
        return false;
    };

    if (high == 3u)
    {
        const std::uint32_t code = BuildPlayerSkillAnimCode(input.raceClass, input.gender, input.activeSkill);
        if (code != 0u)
        {
            res.candidateIds.push_back(code);
            findFirst(res.candidateIds);
        }
    }
    else if (high == 4u)
    {
        if (input.activeSkill.valid && input.activeSkill.isSpecialForce)
        {
            const std::uint8_t weaponByte = input.hasWeapon
                                                ? static_cast<std::uint8_t>((input.weaponItemCode & 0xFF00u) >> 8)
                                                : 0xFFu;
            const std::uint8_t hCls = ClassifyPlayerTargetHeight(input.heightCtx);
            res.candidateIds = GeneratePlayerAnimCandidates(input.raceClass, input.gender, 0x20000001u, 5u, weaponByte, hCls);
            findFirst(res.candidateIds);
        }
        else
        {
            const std::uint32_t wCode = input.hasWeapon ? input.weaponItemCode : 0xFFFFFFFFu;
            const auto signedCands = BuildPlayerForceAnimCandidates(
                input.raceClass, input.gender, a2, input.activeSkill, wCode);
            for (const std::int32_t sc : signedCands)
            {
                res.candidateIds.push_back(static_cast<std::uint32_t>(sc));
            }
            findFirst(res.candidateIds);
        }
    }
    else if (high == 10u)
    {
        res.candidateIds = GenerateAction10AnimCandidates(input.raceClass, input.gender, a2);
        findFirst(res.candidateIds);
    }
    else
    {
        if (a2 != 0xFFFFFFFFu && mode != 0xFFFFFFFFu)
        {
            const std::uint8_t weaponByte = input.hasWeapon
                                                ? static_cast<std::uint8_t>((input.weaponItemCode & 0xFF00u) >> 8)
                                                : 0xFFu;
            const std::uint8_t hCls = ClassifyPlayerTargetHeight(input.heightCtx);
            res.candidateIds = GeneratePlayerAnimCandidates(input.raceClass, input.gender, a2, mode, weaponByte, hCls);
            findFirst(res.candidateIds);
        }
    }

    if (!res.resolved)
    {
        res.resetMotionFlag = true;
    }
    return res;
}

// ---------------------------------------------------------------------------
// sub_00456FE0 (.c:178575) — EquipPlayerVisualSlotById
// ---------------------------------------------------------------------------
bool EquipPlayerVisualSlotById(PlayerProcState& proc, std::uint8_t rawSlotKind,
                               std::uint32_t itemId, bool allocSucceeded) noexcept
{
    if (rawSlotKind > 11u && rawSlotKind != 27u)
    {
        return false;
    }
    std::uint8_t mappedSlot = rawSlotKind;
    if (rawSlotKind == 5u && itemId < 0x50u)
    {
        mappedSlot = 9u;
    }
    else if (rawSlotKind == 27u)
    {
        mappedSlot = 10u;
    }

    if (mappedSlot >= kPlayerVisualSlotCount)
    {
        return false;
    }

    VisualEquipSlotState& slot = proc.slots[mappedSlot];
    if (slot.occupied)
    {
        // Reset existing slot before rebinding (vtable+72)
        slot = VisualEquipSlotState{};
    }

    const std::uint8_t originalKind = (mappedSlot == 9u) ? 5u : ((mappedSlot == 10u) ? 27u : mappedSlot);
    if (!allocSucceeded)
    {
        slot = VisualEquipSlotState{};
        return false;
    }

    slot.occupied = true;
    slot.renderable = true;
    slot.hasMesh = true;
    slot.itemKind = originalKind;
    slot.itemId = itemId;
    slot.scale = (mappedSlot == 6u && proc.raceCode == 4u) ? 1.5f : 1.0f;
    return true;
}

// ---------------------------------------------------------------------------
// sub_00457250 (.c:178652) — EquipPlayerVisualSlotFromItem
// ---------------------------------------------------------------------------
bool EquipPlayerVisualSlotFromItem(PlayerProcState& proc, const PlayerEquipItemInput& item) noexcept
{
    if (!item.valid)
    {
        return false;
    }
    if (!EquipPlayerVisualSlotById(proc, item.rawSlotKind, item.itemId, item.allocSucceeded))
    {
        return false;
    }
    std::uint8_t slotIdx = item.rawSlotKind;
    if (slotIdx == 5u && item.itemId < 0x50u)
    {
        slotIdx = 9u;
    }
    else if (slotIdx == 27u)
    {
        slotIdx = 10u;
    }
    if (slotIdx >= kPlayerVisualSlotCount)
    {
        return false;
    }
    VisualEquipSlotState& slot = proc.slots[slotIdx];
    slot.serial = item.serial;
    slot.upgradeLevel = item.upgradeLevel;
    slot.tableId = item.tableId;
    if (slotIdx == 6u && proc.raceCode == 4u)
    {
        slot.scale = 1.5f;
    }
    return true;
}

// ---------------------------------------------------------------------------
// sub_00457380 (.c:178685) — EquipPlayerVisualSlotIfEmpty
// ---------------------------------------------------------------------------
bool EquipPlayerVisualSlotIfEmpty(PlayerProcState& proc, const PlayerEquipItemInput& item) noexcept
{
    if (!item.valid || item.slotOccupiedInWrapper)
    {
        return false;
    }
    return EquipPlayerVisualSlotFromItem(proc, item);
}

// ---------------------------------------------------------------------------
// sub_00457E30 (.c:178961) — ResetUnitProcPartSlots
// ---------------------------------------------------------------------------
std::size_t ResetUnitProcPartSlots(UnitProcState& unit) noexcept
{
    std::size_t resetCount = 0u;
    for (std::size_t i = 0u; i < kUnitPartSlotCount; ++i)
    {
        VisualEquipSlotState& part = unit.partSlots[i];
        if (part.occupied)
        {
            part.renderable = false;
            part.attachedToSkeleton = false;
            part.itemId = 0xFFFFFFFFu;
            if (part.hasMesh)
            {
                part.boneMatricesSynced = true;
            }
            ++resetCount;
        }
    }
    unit.subMeshReset = true; // sub_7888F0
    return resetCount;
}

// ---------------------------------------------------------------------------
// sub_004584F0 (.c:179188) — BuildUnitAction6VfxDesc
// ---------------------------------------------------------------------------
ActorVfxSpawnDesc BuildUnitAction6VfxDesc(
    const UnitProcState& unit, std::uint32_t actionId, bool hasTarget,
    std::uint32_t targetSerial) noexcept
{
    ActorVfxSpawnDesc desc{};
    desc.kind = 9u;
    switch (actionId)
    {
    case 0x60000000u: desc.vfxId = EncodeUnitVfxId(unit, 0x60000000u, 2u); break;
    case 0x60000001u: desc.vfxId = EncodeUnitVfxId(unit, 0x60000001u, 4u); break;
    case 0x60000005u: desc.vfxId = EncodeUnitVfxId(unit, 0x60000005u, 3u); break;
    case 0x60000006u: desc.vfxId = EncodeUnitVfxId(unit, 0x60000006u, 10u); break;
    default: break;
    }
    if (hasTarget)
    {
        desc.targetSerial = targetSerial;
    }
    return desc;
}

// ---------------------------------------------------------------------------
// sub_00458950 (.c:179389) — BuildUnitAnimCandidates
// ---------------------------------------------------------------------------
std::vector<std::uint32_t> BuildUnitAnimCandidates(
    const UnitProcState& unit, std::uint32_t animMode) noexcept
{
    std::vector<std::uint32_t> candidates;
    if (unit.frameId == 0u || (unit.armSlotKind == 0u && unit.armSubType == 0u))
    {
        return candidates;
    }
    candidates.reserve(2u);
    const std::size_t gIdx = std::min<std::size_t>(unit.gender, 1u);
    const std::uint32_t baseFrame = unit.frameId << 28;
    for (std::size_t i = 0u; i < 2u; ++i)
    {
        std::uint32_t code = baseFrame;
        code |= static_cast<std::uint32_t>(kUnitGenderSearchOrder[gIdx][i]) << 24;
        code |= (animMode & 0xFFu) << 16;
        if (animMode == 5u)
        {
            code |= (static_cast<std::uint32_t>(static_cast<std::uint8_t>(unit.armSlotKind - 40u)) << 12);
        }
        code |= 16u * static_cast<std::uint32_t>(unit.armSubType);
        candidates.push_back(code);
    }
    return candidates;
}
} // namespace synaptix::world
