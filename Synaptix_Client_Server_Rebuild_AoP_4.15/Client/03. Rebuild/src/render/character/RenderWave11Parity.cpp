#include "render/Wave11RenderParity.h"
#include "render/Wave7PreviewRenderer.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace synaptix::render
{
namespace
{
constexpr float kDegToRad = 0.017453292519943295f;

core::Vec3 RotateAroundYawReverse(const core::Vec3& local, float yawDeg) noexcept
{
    // 1:1 sub_46EFA0 (.c:191787): angle = 360.0f - yawDeg around Z/Y drop axis -> (tx, -tz, ty)
    const float rad = (360.0f - yawDeg) * kDegToRad;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const float rx = local.x * c - local.y * s;
    const float ry = local.x * s + local.y * c;
    return {rx, -local.z, ry};
}
} // namespace

bool CharacterPartPoseCache::SaveOrRestore(std::uint32_t partSlot, std::span<PartSubMeshTransforms> subMeshes,
                                           bool save)
{
    // 1:1 sub_4422E0 (RF_Online_415.bin.c:167565-167624): save/restore up to 30 variant matrix blocks per sub-mesh.
    if (partSlot >= kMaxPartSlots || subMeshes.empty())
    {
        return false;
    }

    PartSlotBuffer& slotBuf = slots_[partSlot];
    const std::uint32_t meshCount = static_cast<std::uint32_t>(subMeshes.size());

    if (save && slotBuf.subMeshCount < meshCount)
    {
        for (std::size_t v = 0; v < kMaxVariantSlots; ++v)
        {
            slotBuf.variantMatrices[v].assign(meshCount, core::Mat4{});
        }
        slotBuf.subMeshCount = meshCount;
    }

    for (std::uint32_t j = 0u; j < meshCount; ++j)
    {
        if (!save && j >= slotBuf.subMeshCount)
        {
            return false;
        }
        PartSubMeshTransforms& mesh = subMeshes[j];
        const std::size_t variantCount = (std::min)(mesh.variantTransforms.size(), kMaxVariantSlots);
        if (variantCount > 0u)
        {
            for (std::size_t k = 0u; k < variantCount; ++k)
            {
                if (save)
                {
                    slotBuf.variantMatrices[k][j] = mesh.variantTransforms[k];
                }
                else
                {
                    mesh.variantTransforms[k] = slotBuf.variantMatrices[k][j];
                }
            }
        }
        else if (save)
        {
            slotBuf.variantMatrices[0][j] = mesh.primaryTransform;
        }
        else
        {
            mesh.primaryTransform = slotBuf.variantMatrices[0][j];
        }
    }
    return true;
}

std::uint32_t CharacterPartPoseCache::CachedSubMeshCount(std::uint32_t partSlot) const noexcept
{
    return (partSlot < kMaxPartSlots) ? slots_[partSlot].subMeshCount : 0u;
}

void CharacterPartPoseCache::Clear() noexcept
{
    for (auto& slot : slots_)
    {
        slot.subMeshCount = 0u;
        for (auto& vec : slot.variantMatrices)
        {
            vec.clear();
        }
    }
}

std::uint32_t BroadcastPartActionAndEffect(std::span<PartSlotVisualState> slots, std::int32_t actionId,
                                           std::uint8_t subFlag) noexcept
{
    // 1:1 sub_457680 (11 slots .c:178773) & sub_459640 (7 slots .c:179831)
    std::uint32_t touched = 0u;
    for (PartSlotVisualState& s : slots)
    {
        if (!s.bound)
        {
            continue;
        }
        (void)subFlag;
        if (UpdateEquipObjectVisual(s.equip, actionId))
        {
            ++touched;
        }
        else
        {
            s.equip.actionState = actionId;
            ++touched;
        }
    }
    return touched;
}

std::uint32_t BroadcastPartEnvTint(std::span<PartSlotVisualState> slots, const PartEnvTintBlock& tint) noexcept
{
    // 1:1 sub_457700 / sub_457770 (.c:178785, 178797) & sub_4596C0 (.c:179843)
    std::uint32_t touched = 0u;
    for (PartSlotVisualState& s : slots)
    {
        if (!s.bound)
        {
            continue;
        }
        s.envTint = tint;
        ++touched;
    }
    return touched;
}

std::uint32_t BroadcastPartAlpha(std::span<PartSlotVisualState> slots, float alpha) noexcept
{
    // 1:1 sub_4577A0 (.c:178803) & sub_459730 (.c:179855)
    const float clamped = std::clamp(alpha, 0.0f, 1.0f);
    std::uint32_t touched = 0u;
    for (PartSlotVisualState& s : slots)
    {
        if (!s.bound)
        {
            continue;
        }
        s.alpha = clamped;
        s.equip.alpha = clamped;
        ++touched;
    }
    return touched;
}

std::uint32_t BroadcastPartRenderFlags(std::span<PartSlotVisualState> slots, std::uint32_t flagMask) noexcept
{
    // 1:1 sub_457820 (.c:178815) & sub_4597B0 (.c:179867)
    std::uint32_t touched = 0u;
    for (PartSlotVisualState& s : slots)
    {
        if (!s.bound)
        {
            continue;
        }
        s.renderFlags |= flagMask;
        if ((flagMask & 256u) != 0u)
        {
            s.equip.hasRenderFlag256 = true;
        }
        if ((flagMask & 4u) != 0u)
        {
            s.equip.hasFadeFlag4 = true;
        }
        ++touched;
    }
    return touched;
}

std::uint32_t ClearPartRenderFlags(std::span<PartSlotVisualState> slots, std::uint32_t flagMask) noexcept
{
    // 1:1 sub_4578A0 (.c:178827) & sub_459830 (.c:179879)
    std::uint32_t touched = 0u;
    for (PartSlotVisualState& s : slots)
    {
        if (!s.bound)
        {
            continue;
        }
        s.renderFlags &= ~flagMask;
        if ((flagMask & 256u) != 0u)
        {
            s.equip.hasRenderFlag256 = false;
        }
        if ((flagMask & 4u) != 0u)
        {
            s.equip.hasFadeFlag4 = false;
        }
        ++touched;
    }
    return touched;
}

std::uint32_t BindAndDrawUnitPartSlots(std::span<PartSlotVisualState> unitSlots, CharacterPartPoseCache& cache,
                                       std::vector<UnitPartDrawEntry>& outDraws)
{
    // 1:1 sub_457C70 (RF_Online_415.bin.c:178919-178934): iterate 7 MAU part slots, restore transforms, emit draw.
    const std::size_t count = (std::min)(unitSlots.size(), std::size_t{7u});
    std::uint32_t drawn = 0u;
    for (std::size_t i = 0u; i < count; ++i)
    {
        PartSlotVisualState& slot = unitSlots[i];
        if (!slot.bound)
        {
            continue;
        }
        if (cache.SaveOrRestore(static_cast<std::uint32_t>(i), slot.subMeshes, false))
        {
            outDraws.push_back(UnitPartDrawEntry{
                static_cast<std::uint32_t>(i),
                slot.meshId,
                slot.renderFlags,
                slot.alpha,
            });
            ++drawn;
        }
    }
    return drawn;
}

void ApplyEquippedTalicSocketVisuals(TalicSocketVisualState& state) noexcept
{
    // 1:1 sub_444B30 (RF_Online_415.bin.c:168837-168859): 7 sockets talic glow/stat application + armor sheen refresh.
    state.appliedModifierMask = 0u;
    state.activeSocketCount = 0u;
    for (std::size_t i = 0u; i < 7u; ++i)
    {
        if (state.socketActive[i] == 1u)
        {
            state.appliedModifierMask |= (1u << (state.socketTalicKind[i] & 31u));
            ++state.activeSocketCount;
        }
        else if (state.fallbackVisualActive)
        {
            state.appliedModifierMask |= (1u << i);
        }
    }
    state.aggregatedGlowStrength = std::clamp(static_cast<float>(state.activeSocketCount) / 7.0f, 0.0f, 1.0f);
}

bool AttachTargetOrAuraEffect(TargetAuraAttachmentState& state, bool actorDeadOrHidden, std::uint8_t priority,
                              std::uint32_t effectId, const core::Vec3& bboxMin, const core::Vec3& bboxMax) noexcept
{
    // 1:1 sub_449560 (RF_Online_415.bin.c:171099-171149): attach aura/target mesh, scale in [1.7, 5.0].
    if (actorDeadOrHidden)
    {
        return false;
    }
    if (state.priority != 0u && priority >= state.priority && state.activeEffectId != 0u)
    {
        return false;
    }
    if (state.priority != 0u && priority < state.priority)
    {
        state.activeEffectId = 0u;
        state.priority = 0u;
    }

    state.activeEffectId = effectId;
    state.triggerLockOnCue = (effectId == 301400449u);
    if (state.bboxScale == 0.0f)
    {
        const float sumExtent = (bboxMax.x - bboxMin.x) + (bboxMax.y - bboxMin.y) + (bboxMax.z - bboxMin.z);
        state.bboxScale = std::clamp(sumExtent / 50.0f, 1.7f, 5.0f);
    }
    state.priority = priority;
    return true;
}

bool UpdateTargetOrAuraTransform(TargetAuraAttachmentState& state, bool actorDeadOrHidden, const core::Vec3& actorPos,
                                 float yawDeg, float bboxMaxY) noexcept
{
    // 1:1 sub_4498F0 (RF_Online_415.bin.c:171207-171251): Scale * RotY world transform + bboxMaxY - 2*s & 14*s.
    if (state.priority == 0u)
    {
        return false;
    }
    if (actorDeadOrHidden)
    {
        if (state.activeEffectId != 0u)
        {
            state.activeEffectId = 0u;
            state.priority = 0u;
        }
        return false;
    }

    const float s = (state.bboxScale > 0.0f) ? state.bboxScale : 1.7f;
    const float rad = yawDeg * kDegToRad;
    const float c = std::cos(rad);
    const float sn = std::sin(rad);
    const float yBase = bboxMaxY - s * 2.0f;

    state.worldTransform = core::Mat4{{
        s * c, 0.0f, s * -sn, 0.0f,
        0.0f, s, 0.0f, 0.0f,
        s * sn, 0.0f, s * c, 0.0f,
        actorPos.x, yBase, actorPos.z, 1.0f,
    }};
    state.worldPos = {actorPos.x, yBase, actorPos.z};
    state.indicatorPos = {actorPos.x, yBase + s * 14.0f, actorPos.z};
    return true;
}

std::uint32_t ResolveRaceAuraEffectId(std::uint8_t raceCode) noexcept
{
    // 1:1 sub_462220 (RF_Online_415.bin.c:184615-184645)
    switch (raceCode)
    {
    case 0u:
    case 1u:
        return 301400419u; // Bellato
    case 2u:
    case 3u:
        return 301531491u; // Cora
    case 4u:
        return 301203811u; // Accretia
    default:
        return 0u;
    }
}

bool ResolveAndAttachRaceAuraEffect(TargetAuraAttachmentState& state, std::uint8_t raceCode, bool actorDeadOrHidden,
                                    const core::Vec3& bboxMin, const core::Vec3& bboxMax) noexcept
{
    const std::uint32_t auraId = ResolveRaceAuraEffectId(raceCode);
    if (auraId == 0u)
    {
        return false;
    }
    return AttachTargetOrAuraEffect(state, actorDeadOrHidden, 1u, auraId, bboxMin, bboxMax);
}

bool StepWeaponDrawCombatModeVisual(std::uint8_t combatMode, std::uint8_t prevCombatMode, float currentFps,
                                    EquipObjectVisualState* weaponSlot6,
                                    EquipObjectVisualState* shieldSlot7) noexcept
{
    // 1:1 sub_450310 (RF_Online_415.bin.c:174908-174937): combat/peace toggle weapon+shield draw/holster fade.
    if (combatMode == prevCombatMode)
    {
        return false;
    }

    // Combat=1 -> action 1 + FadeIn(2); Peace=0 -> action 0 + FadeOut(1)
    const std::int32_t targetAction = (combatMode != 0u) ? 1 : 0;
    const EquipVisualFadeMode targetFade =
        (combatMode != 0u) ? EquipVisualFadeMode::FadeIn : EquipVisualFadeMode::FadeOut;
    const float clampedFps = std::clamp(currentFps, 1.0f, 255.0f);
    const std::uint8_t fadeFrames = static_cast<std::uint8_t>(clampedFps);

    bool changed = false;
    for (EquipObjectVisualState* slot : {weaponSlot6, shieldSlot7})
    {
        if (slot != nullptr)
        {
            UpdateEquipObjectVisual(*slot, targetAction);
            BeginEquipVisualFade(*slot, targetFade, fadeFrames);
            changed = true;
        }
    }
    return changed;
}

bool AttachPlayerProcGearAndFade(std::span<PartSlotVisualState> playerSlots, std::uint8_t slotIndex,
                                 bool combatModeActive, std::uint32_t meshId, bool& outRequestStanceSync) noexcept
{
    // 1:1 sub_456BE0 (RF_Online_415.bin.c:178465-178499): slots 6, 7, 27->10 attach + 60-frame fade.
    outRequestStanceSync = false;
    if (slotIndex != 6u && slotIndex != 7u && slotIndex != 27u)
    {
        return false;
    }
    const std::size_t mappedSlot = (slotIndex == 27u) ? 10u : static_cast<std::size_t>(slotIndex);
    if (mappedSlot >= playerSlots.size())
    {
        return false;
    }

    PartSlotVisualState& slot = playerSlots[mappedSlot];
    slot.bound = true;
    slot.meshId = meshId;

    if (combatModeActive)
    {
        if (slot.equip.fadeMode != EquipVisualFadeMode::Visible && slot.equip.fadeMode != EquipVisualFadeMode::FadeIn)
        {
            BeginEquipVisualFade(slot.equip, EquipVisualFadeMode::FadeIn, 60u);
        }
    }
    else
    {
        if (slot.equip.fadeMode != EquipVisualFadeMode::Hidden && slot.equip.fadeMode != EquipVisualFadeMode::FadeOut)
        {
            BeginEquipVisualFade(slot.equip, EquipVisualFadeMode::FadeOut, 60u);
        }
    }

    outRequestStanceSync = (mappedSlot != 7u);
    return true;
}

void StepGroundItemVisual(GroundDropVisualRuntime& runtime, float dtSeconds, const core::Vec3& ownerPos) noexcept
{
    // 1:1 sub_46F4C0 (RF_Online_415.bin.c:191910-191940): CGroundItem::FrameMove fade + attached drop aura update.
    StepEquipVisualFade(runtime.equip);
    if (runtime.attachedDropEffectId != 0u && runtime.attachedToOwner)
    {
        runtime.effectAgeSec += (std::max)(0.0f, dtSeconds);
        runtime.effectWorldPos = ownerPos;
        if (runtime.effectAgeSec >= runtime.effectMaxSec)
        {
            runtime.attachedDropEffectId = 0u;
            runtime.effectAgeSec = 0.0f;
        }
    }
}

void StepEquipObjectFrame(GroundDropVisualRuntime& runtime, float dtSeconds, const core::Vec3& ownerPos,
                          bool clipFinished) noexcept
{
    // 1:1 sub_46FE20 (RF_Online_415.bin.c:192249-192289): CEquipObject::FrameMove state transitions on clip end.
    StepGroundItemVisual(runtime, dtSeconds, ownerPos);
    if (!clipFinished)
    {
        return;
    }

    const std::int32_t act = runtime.equip.actionState;
    if (runtime.equip.ownerType == 8)
    {
        if (act == 4)
        {
            UpdateEquipObjectVisual(runtime.equip, 3);
        }
        else if (act == 1 || act == 5)
        {
            UpdateEquipObjectVisual(runtime.equip, 0);
        }
    }
    else if (act == 1 || act == 3 || act == 4)
    {
        UpdateEquipObjectVisual(runtime.equip, 0);
    }
}

GroundItemRenderOutput BuildGroundItemRenderPass(const GroundItemRenderInput& input, float dtSeconds,
                                                 float& inOutAnimPhase30, std::vector<VfxQuadInstance>& outVfx,
                                                 std::vector<DynamicPointLight>& outLights)
{
    // 1:1 sub_46F1D0 (RF_Online_415.bin.c:191842-191895) & sub_46EFA0 (.c:191787):
    // Ground item 3D drop rendering with projected effect1/effect2 points & talic upgrade shader pass.
    GroundItemRenderOutput out{};
    if (!input.visible)
    {
        return out;
    }

    const float clampedAlpha = std::clamp(input.alpha, 0.0f, 1.0f);
    out.packedColorArgb = ScreenFadePass::PackFadeArgb(0x00FFFFFFu, clampedAlpha);

    for (std::size_t i = 0u; i < 2u; ++i)
    {
        const core::Vec3 rel = RotateAroundYawReverse(input.dummyLocalOffsets[i], input.yawDegrees);
        out.projectedEffectPoints[i] = {
            input.worldPos.x + rel.x,
            input.worldPos.y + rel.y,
            input.worldPos.z + rel.z,
        };
    }

    float bobPhase = input.spinPhase;
    const std::array<GroundDropVisualInput, 1> dropArr{
        GroundDropVisualInput{input.itemCategory, input.rarityTier, input.worldPos, input.boundingRadius,
                              input.yawDegrees, 0u, input.hasTalicShader},
    };
    std::vector<GroundDropVisualOutput> dropOut;
    StepGroundDropVisuals(dropArr, dtSeconds, bobPhase, dropOut, outVfx);

    if (input.hasTalicShader)
    {
        EquippedPartShaderSlot slot = input.talicSlot;
        slot.alpha *= clampedAlpha;
        slot.tintArgb = (slot.tintArgb & 0x00FFFFFFu) | (out.packedColorArgb & 0xFF000000u);
        const std::array<EquippedPartShaderSlot, 1> slotArr{slot};
        StepEquippedPartShaderEffects(slotArr, dtSeconds, input.worldPos, input.yawDegrees, inOutAnimPhase30, outVfx,
                                      outLights);
    }

    out.rendered = true;
    return out;
}

EffectDummyBoneMap MapEffectDummyBones(std::span<const std::string_view> boneNames) noexcept
{
    // 1:1 sub_764C90 (RF_Online_415.bin.c:562589-562646): map 13 dummy bone attachment slots.
    EffectDummyBoneMap map{};
    map.slots.fill(EffectDummyBoneMap::kUnmapped);

    struct BoneSlotMapping
    {
        std::string_view name;
        std::uint8_t slot;
    };
    constexpr BoneSlotMapping kBoneTable[] = {
        {"effect1", 0u},
        {"effect2", 1u},
        {"fire1", 2u},
        {"fire2", 3u},
        {"fire3", 4u},
        {"fire4", 5u},
        {"fire5", 6u},
        {"fire6", 7u},
        {"damage2", 8u},
    };

    char lowered[21]{};
    for (std::size_t j = 0u; j < boneNames.size() && j < 255u; ++j)
    {
        const std::string_view src = boneNames[j];
        const std::size_t n = (std::min)(src.size(), std::size_t{20u});
        for (std::size_t c = 0u; c < n; ++c)
        {
            const unsigned char ch = static_cast<unsigned char>(src[c]);
            lowered[c] = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch + ('a' - 'A')) : static_cast<char>(ch);
        }
        lowered[n] = '\0';
        const std::string_view nameView(lowered, n);
        for (const auto& entry : kBoneTable)
        {
            if (nameView == entry.name)
            {
                map.slots[entry.slot] = static_cast<std::uint8_t>(j);
                break;
            }
        }
    }

    // Critical fallback to bone index 0 for slots 0, 1, 8, and 2 (sub_764C90 .c:562637-562644)
    for (const std::uint8_t criticalSlot : {std::uint8_t{0u}, std::uint8_t{1u}, std::uint8_t{8u}, std::uint8_t{2u}})
    {
        if (map.slots[criticalSlot] == EffectDummyBoneMap::kUnmapped)
        {
            map.slots[criticalSlot] = 0u;
        }
    }
    return map;
}

std::uint16_t ComputeEffectDetailLevel(std::int32_t filterMode, std::uint16_t rawEffectSetting) noexcept
{
    // 1:1 sub_768900 (RF_Online_415.bin.c:563876-563890): word_BBAB14 = 0, 1, or 2.
    if (filterMode == 1 && rawEffectSetting == 0u)
    {
        return 0u;
    }
    if (filterMode == 1 && rawEffectSetting == 3u)
    {
        return 1u;
    }
    return 2u;
}

bool ShouldKeepMagicTrackForDetailLevel(std::uint32_t effectId, std::uint16_t detailLevel) noexcept
{
    // 1:1 sub_768900 (RF_Online_415.bin.c:563891-563930): whitelist preserved under low/medium effect detail.
    if (detailLevel > 1u)
    {
        return true;
    }

    constexpr std::uint32_t kExactKeepIds[] = {
        1358041392u,
        1358041648u,
        1358041136u,
        1358041904u,
        301400449u,
        301531522u,
        301203843u,
    };
    for (const std::uint32_t keepId : kExactKeepIds)
    {
        if (effectId == keepId)
        {
            return true;
        }
    }

    if (effectId > 0xF0000000u && effectId < 0xFFFFFF00u)
    {
        return true;
    }

    if (detailLevel == 1u && (effectId >> 20u) == 287u)
    {
        const std::uint32_t lowShifted = effectId << 20u;
        constexpr std::uint32_t kMedLowMaskExceptions[] = {
            369098752u,
            370147328u,
            371195904u,
            385875968u,
            520093696u,
            521142272u,
            0x20000000u,
        };
        for (const std::uint32_t ex : kMedLowMaskExceptions)
        {
            if (lowShifted == ex)
            {
                return true;
            }
        }
    }
    return false;
}

std::uint16_t FilterMagicTracksByEffectDetail(std::int32_t filterMode, std::uint16_t rawEffectSetting,
                                              std::vector<std::uint32_t>& inOutTrackIds)
{
    // 1:1 sub_768900 (RF_Online_415.bin.c:563876-563937)
    const std::uint16_t detailLevel = ComputeEffectDetailLevel(filterMode, rawEffectSetting);
    if (detailLevel > 1u || inOutTrackIds.empty())
    {
        return detailLevel;
    }

    for (std::size_t i = 0u; i < inOutTrackIds.size();)
    {
        const std::uint32_t id = inOutTrackIds[i];
        if (id == 0u)
        {
            break;
        }
        if (!ShouldKeepMagicTrackForDetailLevel(id, detailLevel))
        {
            inOutTrackIds.erase(inOutTrackIds.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        ++i;
    }
    return detailLevel;
}
} // namespace synaptix::render
