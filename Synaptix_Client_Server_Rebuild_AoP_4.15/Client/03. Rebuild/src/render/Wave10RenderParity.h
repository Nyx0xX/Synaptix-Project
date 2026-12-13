#pragma once

#include "core/MathTypes.h"
#include "render/Wave9RenderEffects.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace synaptix::render
{
// 1. Siege / MAU / multi-muzzle VFX & sound dispatcher (sub_77ECE0 .c:572970, sub_77F0E0 case 33 .c:573159)
struct SiegeMultiMuzzleRequest
{
    std::uint32_t effectCode = 0x50F10001u;
    std::uint8_t actorLevel = 50u;
    std::uint32_t attackMode = 33u;        // 20/33 -> 1345527088u, 21 -> 1345527344u
    std::uint16_t muzzleSlotIndex = 0u;    // tries slot+2, falls back to 1 (if !=0) or 0
    MagicEffectKind effectKind = MagicEffectKind::SiegeOrMauAttack;
    std::uint32_t availableMuzzleMask = 0x3Fu;
    std::uint32_t casterSerial = 0u;
    std::uint32_t targetSerial = 0u;
    core::Vec3 casterPos{};
    core::Vec3 targetPos{};
    float casterYawDeg = 0.0f;
    float durationSec = 1.5f;
    std::uint32_t rngSeed = 0u;
};

struct SiegeMultiMuzzleResult
{
    bool dispatched = false;
    std::uint32_t resolvedEffectCode = 0u;
    std::uint32_t resolvedSoundId = 0u;
    std::uint32_t impactBurstEffectId = 0u;
    std::uint32_t primaryMuzzleSlot = 0u;
    bool secondaryFollowupEmitted = false;
    bool highTierMasked = false;
};

// Dispatches single muzzle volley (sub_77ECE0 .c:572970) into MagicEffectRuntimeManager.
[[nodiscard]] SiegeMultiMuzzleResult DispatchSiegeOrMultiMuzzleEffect(MagicEffectRuntimeManager& manager,
                                                                      const SiegeMultiMuzzleRequest& req);

// Dispatches dual-barrel siege volley (sub_77F0E0 case 33 .c:573159: calls sub_77ECE0 for slot 0 and slot 1).
[[nodiscard]] std::uint32_t DispatchDualMuzzleVolley(MagicEffectRuntimeManager& manager,
                                                     const SiegeMultiMuzzleRequest& baseReq,
                                                     std::array<SiegeMultiMuzzleResult, 2>* outResults = nullptr);

// 2. Dynamic effect arc subdivision & curved tangent evaluator (sub_785F60 .c:576059, sub_785DC0 .c:575990, sub_7845B0)
struct EffectArcSegmentSpec
{
    float tStart = 0.0f;
    float tEnd = 1.0f;
    float arcAngleDeg = 60.0f;
};

struct EffectArcDebugLine
{
    core::Vec3 from{};
    core::Vec3 to{};
    std::uint32_t argb = 0xFFFFFFFFu;
};

struct EffectArcSubdivisionResult
{
    bool valid = false;
    float chordProgress = 0.0f;
    float subSegmentProgress = 0.0f;
    float rotationAngleDeg = 0.0f;
    core::Vec3 subStart{};
    core::Vec3 subEnd{};
    core::Vec3 apexPoint{};
    core::Vec3 tangentPoint{};
    std::array<EffectArcDebugLine, 3> debugLines{};
};

// Evaluates segment subdivision, binormal apex height, and rotated tangent control point (sub_785F60 .c:576059).
[[nodiscard]] EffectArcSubdivisionResult EvaluateEffectArcSubdivision(const core::Vec3& startPos,
                                                                      const core::Vec3& targetPos,
                                                                      const core::Vec3& controlPos,
                                                                      std::span<const EffectArcSegmentSpec> segments);

// 3. VFX & engine memory profiler telemetry overlay formatter (sub_7836C0 .c:575115)
struct VfxProfilerStageSample
{
    std::string name;
    float timeMs = 0.0f;
    float percent = 0.0f;
};

struct VfxCharacterCpuSample
{
    std::uint32_t characterIndex = 0u;
    std::int64_t ticks = 0;
};

struct VfxProfilerSnapshot
{
    std::int32_t telemetryLevel = 3;
    bool overlayEnabled = true;

    std::int32_t dmallocCount = 0;
    std::int32_t dmallocSizeBytes = 0;
    std::int32_t r3TexCount = 0;
    std::int32_t texNumCount = 0;

    std::array<std::uint32_t, 16> magicStack{};
    std::vector<std::uint32_t> activeMagicCodes;
    std::vector<std::uint32_t> activeEffectCodes;

    std::int32_t particleCount = 0;
    std::int32_t meshEffectCount = 0;
    std::int32_t emitterCount = 0;
    std::int32_t loadedEntityCount = 0;
    std::int32_t loadedEffectCount = 0;

    std::array<std::uint32_t, 4> dynamicMemBytes{};
    std::array<std::uint32_t, 4> assetMemBytes{};
    std::uint32_t bspMeshBytes = 0u;
    std::uint32_t bspAuxBytes = 0u;
    std::int32_t bspBlockCount = 0;
    std::uint32_t vertexPoolBytes = 0u;
    std::uint32_t lightmapBytes = 0u;

    float realtimeFrame = 0.0f;
    std::uint32_t frame30Ticks = 0u;
    std::vector<VfxProfilerStageSample> renderStages;
    std::vector<VfxCharacterCpuSample> characterSamples;
    std::int64_t totalCpuTicks = 0;
    float fps = 0.0f;
};

struct ProfilerOverlayLine
{
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint32_t argb = 0xFFFFFFFFu;
    float scale = 1.0f;
    std::string text;
};

// Formats exact sub_7836C0 profiler HUD overlay strings and screen positions when telemetryLevel >= 3 && overlayEnabled.
[[nodiscard]] std::size_t FormatVfxProfilerOverlay(const VfxProfilerSnapshot& snapshot,
                                                   std::vector<ProfilerOverlayLine>& outLines);

// 4. CEquipObject equipped visual state, special-unit yaw hook & fade state machine (sub_46FFB0 .c:192297)
enum class EquipVisualFadeMode : std::uint8_t
{
    None = 0u,
    FadeOut = 1u,
    FadeIn = 2u,
    Hidden = 3u,
    Visible = 4u
};

struct EquipObjectVisualState
{
    std::int8_t ownerType = 0;            // 8 = unit/MAU special owner with flag 256 & yaw hook
    std::int32_t actionState = 0;
    std::uint32_t animStartFrame = 0u;
    std::uint32_t animEndFrame = 160u;
    std::uint32_t slotPartId = 0u;
    std::uint8_t talicTier = 0u;
    std::uint32_t availableClipMask = 0x1u; // bit k => actionState k has dedicated clip
    std::int32_t activeClipId = 0;

    bool hasRenderFlag256 = false;
    bool hasFadeFlag4 = false;
    EquipVisualFadeMode fadeMode = EquipVisualFadeMode::None;
    std::uint8_t fadeDurationFrames = 60u;
    std::uint8_t fadeCurrentFrame = 0u;
    float alpha = 1.0f;

    std::uint32_t attachedEffectId = 0u;
    float ownerYawDeg = 0.0f;
    float facingOffsetDeg = 0.0f;
    bool pendingTurnReverseFlag = false; // dword_BE8EB8
};

// Mirrors CEquipObject::UpdateVisual (sub_46FFB0 .c:192297 -> sub_46F5B0 .c:191940 -> sub_46F690 .c:191982).
bool UpdateEquipObjectVisual(EquipObjectVisualState& state, std::int32_t actionState) noexcept;

// Initializes fade-in / fade-out transition (sub_470280 .c:192411; duration 0 defaults to 60 frames).
void BeginEquipVisualFade(EquipObjectVisualState& state, EquipVisualFadeMode mode,
                          std::uint8_t durationFrames = 60u) noexcept;

// Advances fade alpha and visibility bits per frame (sub_470400 .c:192431).
void StepEquipVisualFade(EquipObjectVisualState& state) noexcept;
} // namespace synaptix::render
