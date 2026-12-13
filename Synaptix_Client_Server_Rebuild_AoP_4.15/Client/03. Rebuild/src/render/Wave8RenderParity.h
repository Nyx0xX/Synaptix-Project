#pragma once

#include "assets/MapFiles.h"
#include "core/MathTypes.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace synaptix::render
{
// CR3Sky Rayleigh/Mie atmospheric scattering parameters (sub_89AC00, RF_Online_415.bin.c:713345-713650).
struct SkyAtmosphereParams
{
    bool enabled = true;
    float dayTimeHours = 12.0f; // Native flt_29109FC range [0..24)
    float betaRayleighScale = 1.0f;
    float betaMieScale = 1.0f;
    float mieAnisotropyG = 0.72f;
    float exposure = 1.65f;
};

struct SkyHemisphereResult
{
    core::Vec3 sunDirection{0.0f, -1.0f, 0.0f};
    core::Vec3 sunColor{1.0f, 0.98f, 0.94f};
    core::Vec3 hemisphereAmbient{0.48f, 0.54f, 0.68f};
    core::Vec3 fogColor{0.62f, 0.72f, 0.84f};
    std::array<std::uint32_t, 17u * 17u> hemisphereLutArgb{}; // 17x17 sky dome ARGB8 samples
};

// Evaluates 1:1 CR3Sky single-scattering ARGB8 sky color along viewRay (sub_89AC00, sub_8B3270, sub_8B3620).
[[nodiscard]] std::uint32_t EvaluateRayleighMieSkySample(const core::Vec3& viewRay,
                                                         const SkyAtmosphereParams& params) noexcept;

// Integrates 17x17 hemisphere dome for sun tint, hemisphere ambient, and atmospheric fog (sub_89AC00).
[[nodiscard]] SkyHemisphereResult ComputeSkyHemisphereAndAmbient(const SkyAtmosphereParams& params) noexcept;

// CAniObject 0x2000 event-triggered door/gate/bridge playback state (sub_8E22C0, sub_8E2370, sub_8E2470).
struct AniObjectEventState
{
    std::uint16_t objectId = 0; // 1-based objectId in BSP
    std::int16_t eventId = -1;
    std::uint16_t flags = 0;    // Bit 0x2000 marks event object; low nibble 0/2/4/5 tracks playback state
    std::int32_t totalFrames = 0;
    float currentFrame = 0.0f;
    bool paused = false;
};

// Applies command (1 = open forward, 3 = close reverse) matching sub_8E22C0 (by eventId) and sub_8E2370 (all 0x2000).
bool TriggerAniObjectEvent(std::vector<AniObjectEventState>& objects, std::int16_t eventId, std::uint32_t command,
                           bool applyToAllEventObjects = false) noexcept;

// Steps CAniObject event state machines at 30 fps (sub_8E2470: sub_89C3C0() * 30.0f), clamping/freezing at bounds.
void StepAniObjectEvents(std::vector<AniObjectEventState>& objects, float dtSeconds) noexcept;

// CLevel 3x3x3 seamless world-block streaming grid (sub_8D5730 .c:754212, sub_8D4390 .c:753127).
struct StreamedBlockCell
{
    int dx = 0;
    int dy = 0;
    int dz = 0;
    int blockX = 0;
    int blockY = 0;
    int blockZ = 0;
    std::string blockLabel; // Exact "%d %d %d" tag built by sub_8D5730 (.c:754294)
};

struct BlockStreamTransition
{
    std::vector<StreamedBlockCell> newlyEntered;
    std::vector<StreamedBlockCell> exited;
    bool shifted = false;
};

class WorldBlockStreamer
{
public:
    void Configure(int gridCountX, int gridCountY, int gridCountZ, float blockSizeX = 1024.0f,
                   float blockSizeY = 1024.0f, float blockSizeZ = 1024.0f) noexcept;
    BlockStreamTransition UpdateCenterBlock(int centerX, int centerY, int centerZ);
    BlockStreamTransition UpdateForWorldPosition(const core::Vec3& worldPos);

    [[nodiscard]] const std::array<StreamedBlockCell, 27>& ActiveWindow() const noexcept { return activeWindow_; }
    [[nodiscard]] std::array<int, 3> ClampedCenter() const noexcept { return clampedCenter_; }
    [[nodiscard]] std::array<int, 3> WindowOrigin() const noexcept { return windowOrigin_; }
    [[nodiscard]] bool ContainsBlock(int bx, int by, int bz) const noexcept;

private:
    std::array<int, 3> gridDims_{3, 3, 3};
    std::array<float, 3> blockSize_{1024.0f, 1024.0f, 1024.0f};
    std::array<int, 3> clampedCenter_{1, 1, 1};
    std::array<int, 3> windowOrigin_{0, 0, 0};
    std::array<StreamedBlockCell, 27> activeWindow_{};
    bool initialized_ = false;
};

// CEntity multi-pass alpha-sorted / gradient-tint / bone-attachment parity (sub_8CE170 .c:747835).
inline constexpr std::uint32_t kEntityFlagMultiPass = 0x4000u;
inline constexpr std::uint32_t kEntityFlagBoneAttach = 0x8000u;
inline constexpr std::uint32_t kEntityFlagRadialFade = 0x80000u;

// Computes CEntity ARGB8 tint + radial boundary fade matching sub_8CE170 (.c:748081-748135).
[[nodiscard]] std::uint32_t ComputeEntityMultiPassTint(std::uint32_t entityFlags, std::uint32_t tintArgb,
                                                       const core::Vec3& entityCenter, const core::Vec3& partWorldPos,
                                                       const core::Vec3& bboxMin, const core::Vec3& bboxMax) noexcept;

// Computes bone-attached entity world matrix matching sub_8CE170 flag 0x8000 (attaching localWorld to boneWorld).
[[nodiscard]] core::Mat4 ComposeEntityBoneWorld(const core::Mat4& localWorld, const core::Mat4* boneWorldMatrix,
                                                std::uint32_t entityFlags) noexcept;
} // namespace synaptix::render
