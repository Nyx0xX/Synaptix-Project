#pragma once

#include "assets/MapFiles.h"
#include "core/MathTypes.h"
#include "core/Result.h"
#include "render/RenderDevice.h"
#include "render/SceneTarget.h"
#include "render/Wave8RenderParity.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace synaptix::render
{
struct PreviewSceneStats
{
    std::uint32_t mapVertices = 0;
    std::uint32_t mapIndices = 0;
    std::uint32_t mapDiffuseTextures = 0;
    std::uint32_t mapLightmapTextures = 0;
    std::uint32_t characterMeshes = 0;
    std::uint32_t characterVertices = 0;
    std::uint32_t characterIndices = 0;
    std::uint32_t characterTextures = 0;
    std::uint32_t ebpPropsLoaded = 0;
    std::uint32_t skyboxVertices = 0;
    std::uint32_t animatedMaterialBatches = 0;
    std::uint32_t multiLayerOverlayBatches = 0;
    std::uint32_t animatedR3eObjects = 0;
    std::uint32_t cameraTrackCount = 0;
    std::uint32_t mapHelperCount = 0;
    std::uint32_t visibleDrawBatches = 0;
    std::uint32_t culledDrawBatches = 0;
    std::uint32_t visibleBspLeaves = 0;
    std::uint32_t effectR3eDraws = 0;
    std::uint32_t activePointLights = 0;
    bool inInteriorZone = false;
    bool hasFog = false;
    float fogR = 0.0f;
    float fogG = 0.0f;
    float fogB = 0.0f;
    float fogStart = 400.0f;
    float fogEnd = 2400.0f;
    bool hasMap = false;
    bool hasCharacter = false;
};

struct EffectEntityInstance
{
    std::uint32_t handle = 0;
    core::Vec3 worldPos{};
    float yawRad = 0.0f;
    float scale = 1.0f;
    float elapsedSeconds = 0.0f;
    float alpha = 1.0f;
    std::uint32_t entityFlags = 0u;
    std::uint32_t tintArgb = 0xFFFFFFFFu;
    core::Mat4 boneWorldMatrix{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                1.0f}};
    bool hasBoneMatrix = false;
};

// D3D11 visual verification scene for GM-2: renders real shipped RF Online 4.15 .bsp + .r3m + .r3t + Lgt.r3t maps
// and .bn + .msh + .RFS/.RFT character meshes using RenderDevice and D3D11StateCache. Retains CPU copies of geometry
// and decoded textures so OnDeviceLost / OnDeviceRestored rebuild all GPU resources cleanly with zero leaks.
class AssetPreviewScene final : public IDeviceResource
{
public:
    explicit AssetPreviewScene(RenderDevice& device);
    ~AssetPreviewScene() override;
    AssetPreviewScene(const AssetPreviewScene&) = delete;
    AssetPreviewScene& operator=(const AssetPreviewScene&) = delete;

    [[nodiscard]] core::Result<void> Initialize();
    [[nodiscard]] core::Result<void> LoadMap(const std::filesystem::path& clientRoot, std::string_view mapSpec);
    [[nodiscard]] core::Result<void> LoadCharacter(const std::filesystem::path& clientRoot, std::string_view charSpec);
    [[nodiscard]] core::Result<void> LoadCameraTrack(const std::filesystem::path& camPath);
    void LoadSyntheticTestScene();

    void Draw(SceneTarget& target, double elapsedSeconds, float cameraDistanceOverride = 0.0f);
    void DrawWithViewProjection(SceneTarget& target, const core::Mat4& viewProjection,
                                const core::Vec3& cameraPos = {});

    void SetDynamicPointLights(std::span<const DynamicPointLight> lights) noexcept;
    void SetElapsedSeconds(float seconds) noexcept;
    void SetMapHelpers(assets::MapHelperSpt helpers);
    void UpdateMapHelperZone(const core::Vec3& playerPos, float dtSeconds) noexcept;
    void SetEnvironmentLighting(const EnvironmentLightingState& state) noexcept;
    void SetSkyAtmosphereParams(const SkyAtmosphereParams& params) noexcept;
    [[nodiscard]] SkyHemisphereResult SkyAtmosphereResult() const noexcept;
    bool TriggerMapEventAnimation(std::int16_t eventId, std::uint32_t command, bool allEventObjects = false) noexcept;
    void StepMapEventAnimations(float dtSeconds) noexcept;
    [[nodiscard]] float EventAnimationFrame(std::uint16_t objectId) const noexcept;
    [[nodiscard]] std::uint32_t EventAnimationCount() const noexcept;
    void ConfigureWorldStreaming(int gridX, int gridY, int gridZ, float blockSizeX = 1024.0f,
                                 float blockSizeY = 1024.0f, float blockSizeZ = 1024.0f) noexcept;
    BlockStreamTransition UpdateWorldBlockStreaming(const core::Vec3& worldPos);
    [[nodiscard]] std::uint32_t ActiveStreamedBlockCount() const noexcept;
    void SetFrustumCullingEnabled(bool enabled) noexcept;

    [[nodiscard]] core::Result<std::uint32_t> RegisterEffectEntityR3e(const std::filesystem::path& r3ePath);
    [[nodiscard]] core::Result<std::uint32_t> RegisterEffectEntityBytes(
        std::span<const std::uint8_t> r3eBytes, std::span<const std::uint8_t> r3mBytes = {},
        std::span<const std::uint8_t> r3tBytes = {});
    void SetActiveEffectEntities(std::span<const EffectEntityInstance> instances);
    [[nodiscard]] std::uint32_t RegisteredEffectEntityCount() const noexcept;
    [[nodiscard]] std::uint32_t ActivePointLightCount() const noexcept;
    [[nodiscard]] bool IsFrustumCullingEnabled() const noexcept;

    [[nodiscard]] EnvironmentLightingState EnvironmentLighting() const noexcept;
    [[nodiscard]] std::uint32_t MapHelperCount() const noexcept;
    [[nodiscard]] bool IsInsideInteriorZone() const noexcept;
    [[nodiscard]] bool HasCameraTrack() const noexcept;
    [[nodiscard]] std::uint32_t CameraTrackCount() const noexcept;
    [[nodiscard]] core::Vec3 MapGroundFocusPoint() const noexcept;
    [[nodiscard]] std::optional<std::size_t> FindCameraTrackIndex(std::string_view name) const noexcept;
    [[nodiscard]] bool EvaluateCameraTrack(double elapsedSeconds, float aspect, core::Mat4& outViewProj,
                                           core::Vec3& outEye, std::size_t cameraIndex = 0) const noexcept;
    [[nodiscard]] bool EvaluateCameraTrackWithForward(double elapsedSeconds, float aspect, core::Mat4& outViewProj,
                                                      core::Vec3& outEye, core::Vec3& outForward,
                                                      std::size_t cameraIndex = 0,
                                                      bool freezeAtStartFrame = false) const noexcept;

    [[nodiscard]] PreviewSceneStats Stats() const noexcept;

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;

private:
    struct Impl;
    struct Gpu;

    [[nodiscard]] core::Result<void> CreateShadersAndStates();
    [[nodiscard]] bool UploadGpuAssets();

    RenderDevice& device_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Impl> impl_;
    std::unique_ptr<Gpu> gpu_;
};
} // namespace synaptix::render
