#pragma once

#include "core/MathTypes.h"
#include "render/Wave9RenderEffects.h"
#include "render/Wave10RenderParity.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace synaptix::render
{
// 1. Character / Unit sub-mesh variant transform cache (sub_4422E0 .c:167565)
struct PartSubMeshTransforms
{
    core::Mat4 primaryTransform{};
    std::vector<core::Mat4> variantTransforms; // up to 30 variant/material matrices per sub-mesh
};

class CharacterPartPoseCache
{
public:
    static constexpr std::size_t kMaxVariantSlots = 30u;

    // Saves (save=true) or restores (save=false) up to 30 4x4 transform blocks per sub-mesh for partSlot (sub_4422E0).
    bool SaveOrRestore(std::uint32_t partSlot, std::span<PartSubMeshTransforms> subMeshes, bool save);

    [[nodiscard]] std::uint32_t CachedSubMeshCount(std::uint32_t partSlot) const noexcept;
    void Clear() noexcept;

private:
    static constexpr std::size_t kMaxPartSlots = 16u;
    struct PartSlotBuffer
    {
        std::uint32_t subMeshCount = 0u;
        std::array<std::vector<core::Mat4>, kMaxVariantSlots> variantMatrices{};
    };
    std::array<PartSlotBuffer, kMaxPartSlots> slots_{};
};

// 2. Character / MAU part-slot visual state & multi-slot broadcast (sub_457680..sub_4578A0, sub_459640..sub_459830, sub_457C70)
struct PartEnvTintBlock
{
    std::array<std::uint32_t, 17> rawWords{}; // 0x44 bytes synced via sub_457770 (.c:178797)
};

struct PartSlotVisualState
{
    bool bound = false;
    std::uint32_t meshId = 0u;
    std::uint32_t renderFlags = 0u;
    float alpha = 1.0f;
    PartEnvTintBlock envTint{};
    EquipObjectVisualState equip{};
    std::vector<PartSubMeshTransforms> subMeshes;
};

struct UnitPartDrawEntry
{
    std::uint32_t partSlot = 0u;
    std::uint32_t meshId = 0u;
    std::uint32_t renderFlags = 0u;
    float alpha = 1.0f;
};

// Broadcasts action/effect across bound slots (11 slots CPlayerProc sub_457680, 7 slots CUnitProc sub_459640).
std::uint32_t BroadcastPartActionAndEffect(std::span<PartSlotVisualState> slots, std::int32_t actionId,
                                           std::uint8_t subFlag) noexcept;

// Copies 0x44-byte env/material tint block into every bound slot (sub_457700 / sub_457770 / sub_4596C0).
std::uint32_t BroadcastPartEnvTint(std::span<PartSlotVisualState> slots, const PartEnvTintBlock& tint) noexcept;

// Sets alpha across every bound slot (sub_4577A0 / sub_459730).
std::uint32_t BroadcastPartAlpha(std::span<PartSlotVisualState> slots, float alpha) noexcept;

// Sets render flag bits across every bound slot (sub_457820 / sub_4597B0).
std::uint32_t BroadcastPartRenderFlags(std::span<PartSlotVisualState> slots, std::uint32_t flagMask) noexcept;

// Clears render flag bits across every bound slot (sub_4578A0 / sub_459830).
std::uint32_t ClearPartRenderFlags(std::span<PartSlotVisualState> slots, std::uint32_t flagMask) noexcept;

// Restores cached sub-mesh matrices for bound MAU slots (0..6) and collects draw entries (sub_457C70 .c:178919).
std::uint32_t BindAndDrawUnitPartSlots(std::span<PartSlotVisualState> unitSlots, CharacterPartPoseCache& cache,
                                       std::vector<UnitPartDrawEntry>& outDraws);

// 3. Upgrade/talic socket visual evaluator (sub_444B30 .c:168837)
struct TalicSocketVisualState
{
    std::array<std::uint8_t, 7> socketActive{};
    std::array<std::uint8_t, 7> socketTalicKind{};
    bool fallbackVisualActive = false;
    std::uint32_t appliedModifierMask = 0u;
    std::uint32_t activeSocketCount = 0u;
    float aggregatedGlowStrength = 0.0f;
};

// Applies equipped item 7-socket talic visual modifiers (sub_444B30 .c:168837).
void ApplyEquippedTalicSocketVisuals(TalicSocketVisualState& state) noexcept;

// 4. Target ring / race aura attachment & world transform (sub_449560 .c:171099, sub_4498F0 .c:171207, sub_462220 .c:184615)
struct TargetAuraAttachmentState
{
    std::uint8_t priority = 0u;
    std::uint32_t activeEffectId = 0u;
    bool triggerLockOnCue = false; // a4 == 301400449u
    float bboxScale = 0.0f;        // clamped [1.7f, 5.0f]
    core::Vec3 worldPos{};
    core::Vec3 indicatorPos{};
    core::Mat4 worldTransform{};
};

// Attaches target/aura effect mesh with bbox scale clamped to [1.7, 5.0] (sub_449560 .c:171099).
bool AttachTargetOrAuraEffect(TargetAuraAttachmentState& state, bool actorDeadOrHidden, std::uint8_t priority,
                              std::uint32_t effectId, const core::Vec3& bboxMin, const core::Vec3& bboxMax) noexcept;

// Updates attached target/aura world matrix & indicator Y offset (sub_4498F0 .c:171207).
bool UpdateTargetOrAuraTransform(TargetAuraAttachmentState& state, bool actorDeadOrHidden, const core::Vec3& actorPos,
                                 float yawDeg, float bboxMaxY) noexcept;

// Maps race code to Bellato (301400419), Cora (301531491), or Accretia (301203811) aura ID and attaches (sub_462220).
[[nodiscard]] std::uint32_t ResolveRaceAuraEffectId(std::uint8_t raceCode) noexcept;
bool ResolveAndAttachRaceAuraEffect(TargetAuraAttachmentState& state, std::uint8_t raceCode, bool actorDeadOrHidden,
                                    const core::Vec3& bboxMin, const core::Vec3& bboxMax) noexcept;

// 5. CPlayer/CPlayerProc weapon-draw fade & CEquipObject/CGroundItem FrameMove (sub_450310, sub_456BE0, sub_46F4C0, sub_46FE20, sub_46F1D0)
struct GroundDropVisualRuntime
{
    bool attachedToOwner = false;
    std::uint32_t attachedDropEffectId = 0u;
    float effectAgeSec = 0.0f;
    float effectMaxSec = 2.0f;
    core::Vec3 effectWorldPos{};
    EquipObjectVisualState equip{};
};

struct GroundItemRenderInput
{
    bool visible = true;
    core::Vec3 worldPos{};
    float yawDegrees = 0.0f;
    float boundingRadius = 3.0f;
    float spinPhase = 0.0f;
    float alpha = 1.0f;
    std::uint32_t itemCategory = 0u;
    std::uint32_t rarityTier = 0u;
    bool hasTalicShader = false;
    std::array<core::Vec3, 2> dummyLocalOffsets{}; // effect1, effect2
    EquippedPartShaderSlot talicSlot{};
};

struct GroundItemRenderOutput
{
    bool rendered = false;
    std::uint32_t packedColorArgb = 0xFFFFFFFFu;
    std::array<core::Vec3, 2> projectedEffectPoints{};
};

// Steps combat-mode transitions on weapon slot 6 and offhand slot 7 (sub_450310 .c:174908).
bool StepWeaponDrawCombatModeVisual(std::uint8_t combatMode, std::uint8_t prevCombatMode, float currentFps,
                                    EquipObjectVisualState* weaponSlot6,
                                    EquipObjectVisualState* shieldSlot7) noexcept;

// Attaches player weapon (6), shield (7), or cloak (27->10) mesh and sets 60-frame fade (sub_456BE0 .c:178465).
bool AttachPlayerProcGearAndFade(std::span<PartSlotVisualState> playerSlots, std::uint8_t slotIndex,
                                 bool combatModeActive, std::uint32_t meshId, bool& outRequestStanceSync) noexcept;

// Steps CGroundItem animation fade and attached drop aura tracking (sub_46F4C0 .c:191910).
void StepGroundItemVisual(GroundDropVisualRuntime& runtime, float dtSeconds, const core::Vec3& ownerPos) noexcept;

// Steps CEquipObject::FrameMove state machine after clip completion (sub_46FE20 .c:192249).
void StepEquipObjectFrame(GroundDropVisualRuntime& runtime, float dtSeconds, const core::Vec3& ownerPos,
                          bool clipFinished) noexcept;

// Evaluates CGroundItem 3D render pass, effect1/effect2 projection (sub_46EFA0), and talic glow (sub_46F1D0 .c:191842).
GroundItemRenderOutput BuildGroundItemRenderPass(const GroundItemRenderInput& input, float dtSeconds,
                                                 float& inOutAnimPhase30, std::vector<VfxQuadInstance>& outVfx,
                                                 std::vector<DynamicPointLight>& outLights);

// 6. CEffectManager 13-slot dummy bone mapper (sub_764C90 .c:562589)
struct EffectDummyBoneMap
{
    static constexpr std::uint8_t kUnmapped = 255u;
    std::array<std::uint8_t, 13> slots{}; // 0=effect1, 1=effect2, 2..7=fire1..fire6, 8=damage2, 9..12 unmapped
};

// Maps lowercased mesh bone names ("effect1", "effect2", "damage2", "fire1".."fire6") to slots 0..12 (sub_764C90).
[[nodiscard]] EffectDummyBoneMap MapEffectDummyBones(std::span<const std::string_view> boneNames) noexcept;

// 7. Effect-detail-level magic track culling / whitelist filter (sub_768900 .c:563876)
[[nodiscard]] std::uint16_t ComputeEffectDetailLevel(std::int32_t filterMode, std::uint16_t rawEffectSetting) noexcept;

[[nodiscard]] bool ShouldKeepMagicTrackForDetailLevel(std::uint32_t effectId, std::uint16_t detailLevel) noexcept;

// Computes detail level (0/1/2) and culls non-whitelisted magic track IDs when detailLevel <= 1 (sub_768900).
std::uint16_t FilterMagicTracksByEffectDetail(std::int32_t filterMode, std::uint16_t rawEffectSetting,
                                              std::vector<std::uint32_t>& inOutTrackIds);
} // namespace synaptix::render
