#pragma once

#include "assets/ModelFiles.h"
#include "assets/SkeletalPose.h"
#include "core/JobSystem.h"
#include "core/MathTypes.h"
#include "core/Result.h"
#include "render/RenderDevice.h"
#include "render/SceneTarget.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synaptix::render
{
inline constexpr std::uint32_t kMaxBonesPerSkeleton = 96;
inline constexpr std::uint32_t kMaxLod0Characters = 32;
inline constexpr std::uint32_t kLodPhaseBuckets = 16;
inline constexpr std::uint32_t kMaxActorCategories = 10; // 0..4 Players, 5 Monster, 6 NPC, 7 Unit/MAU, 8 Animus, 9 GuardTower
inline constexpr std::size_t kMaxModularSlots = 11; // 0=Upper, 1=Lower, 2=Glove, 3=Shoe, 4=Face, 5=Weapon, 6=Cloak, 7=Shield, 8=Hair, 9=ArmorHelmet, 10=SiegeKit
inline constexpr std::size_t kMaxAnimStates = 9; // 0=PeaceIdle, 1=Move, 2=Attack, 3=SkillCast, 4=Hit, 5=Death, 6=Sit, 7=Mount, 8=LobbyStand

struct ModularPartAsset
{
    std::uint16_t itemId = 0;
    std::uint8_t slot = 0; // 0..7
    assets::MeshFile mesh;
    std::uint32_t texWidth = 0;
    std::uint32_t texHeight = 0;
    std::uint32_t texDxgiFormat = 28; // DXGI_FORMAT_R8G8B8A8_UNORM
    std::uint32_t texRowPitch = 0;
    std::vector<std::uint8_t> texRgba8; // mip 0 payload; white 1x1 fallback when empty
};

struct ModularRaceAsset
{
    std::string name;
    assets::Skeleton skeleton;
    std::array<assets::AnimationFile, kMaxAnimStates> animations; // 0=Idle, 1=Move, 2=Attack, 3=SkillCast, 4=Hit, 5=Death, 6=Sit, 7=Mount
    std::vector<ModularPartAsset> parts;
    std::array<std::int32_t, kMaxModularSlots> defaultPartIndices{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
};

struct CharacterRenderInput
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
    float scale = 1.0f;
    std::uint8_t raceCode = 0;     // 0..9 (0..4 Players, 5 Monster, 6 NPC, 7 Unit/MAU, 8 Animus, 9 GuardTower)
    std::uint8_t animState = 0;    // 0..8 (0=PeaceIdle, 1=Move, 2=Attack, 3=SkillCast, 4=Hit, 5=Death, 6=Sit, 7=Mount, 8=LobbyStand)
    std::uint8_t upgradeLevel = 0; // 0..7
    float animTime = 0.0f;
    float distSq = 0.0f;
    std::array<std::uint16_t, kMaxModularSlots> equipParts{0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu,
                                                           0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu};
    bool combatMode = true;
    bool showHelmet = true;
    std::uint32_t baseShape = 0u;
    std::uint8_t prevAnimState = 0;
    float prevAnimTime = 0.0f;
    float animBlendAlpha = 1.0f;
    float animSpeed = 1.0f;
    float stealthAlpha = 1.0f; // 1.0 = opaque, 0.15..0.55 = stealth/cloaked fade
    float hitFlash = 0.0f;     // [0..1] crisp impact rim flash highlight
    std::uint8_t auraKind = 0; // 0 = none, 1 = Hero/Champion aura, 2 = Boss/PitBoss aura
};

struct ModularRenderStats
{
    std::uint32_t charactersSubmitted = 0;
    std::uint32_t lod0Characters = 0;
    std::uint32_t lod12Characters = 0;
    std::uint32_t instancedDrawCalls = 0;
    std::uint32_t totalPartInstances = 0;
};

// Parallel skeletal animation + GPU-skinned hardware-instanced modular character renderer for GM-4.
// Collapses 500 multi-part characters into sorted DrawIndexedInstanced batches with distance LOD and +1..+7 glow.
class ModularCharacterRenderer final : public IDeviceResource
{
public:
    explicit ModularCharacterRenderer(RenderDevice& device);
    ~ModularCharacterRenderer() override;
    ModularCharacterRenderer(const ModularCharacterRenderer&) = delete;
    ModularCharacterRenderer& operator=(const ModularCharacterRenderer&) = delete;

    [[nodiscard]] core::Result<void> Initialize();
    void RegisterRace(std::uint8_t raceCode, ModularRaceAsset asset);
    void RegisterSyntheticTestRace(std::uint8_t raceCode = 0);
    [[nodiscard]] core::Result<void> UploadRegisteredAssets();
    [[nodiscard]] std::uint32_t RegisteredRaceCount() const noexcept;
    [[nodiscard]] std::uint32_t LoadedTextureCount() const noexcept;
    [[nodiscard]] bool IsRealRaceRegistered(std::uint8_t raceCode) const noexcept;
    [[nodiscard]] std::int32_t ResolvePartForItemId(std::uint8_t raceCode, std::uint8_t slot,
                                                    std::uint16_t itemId) const noexcept;
    [[nodiscard]] std::int32_t ResolveBoneIndexForSlot(std::uint8_t raceCode, std::uint8_t slot,
                                                       std::string_view explicitParentName = {}) const noexcept;
    void SetFogParams(bool enabled, float r, float g, float b, float startDist, float endDist) noexcept;
    void SetDynamicPointLights(std::span<const DynamicPointLight> lights) noexcept;
    void SetEnvironmentLighting(const EnvironmentLightingState& state) noexcept;
    [[nodiscard]] EnvironmentLightingState EnvironmentLighting() const noexcept;

    // Evaluates skeletal poses across worker threads and prepares sorted instanced draw batches.
    void PrepareFrame(core::JobSystem& jobs, std::span<const CharacterRenderInput> characters, float elapsedSeconds);
    void Draw(const core::Mat4& viewProjection, const core::Vec3& cameraPos = {});

    [[nodiscard]] ModularRenderStats Stats() const noexcept { return stats_; }

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;

private:
    struct Impl;
    struct Gpu;

    [[nodiscard]] core::Result<void> CreateShadersAndStates();
    [[nodiscard]] bool UploadGpuMeshesAndBuffers();

    RenderDevice& device_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Impl> impl_;
    std::unique_ptr<Gpu> gpu_;
    ModularRenderStats stats_{};
};
} // namespace synaptix::render
