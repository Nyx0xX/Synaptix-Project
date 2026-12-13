#pragma once

#include "core/MathTypes.h"
#include "core/Result.h"
#include "render/RenderDevice.h"

#include <cstdint>
#include <memory>
#include <vector>

struct ID3D11ShaderResourceView;

namespace synaptix::render
{
// Parameters for native fullscreen alpha screen fade (DrawFadeScreen sub_89CF40, RF_Online_415.bin.c:714790-714810).
struct ScreenFadeParams
{
    std::uint32_t rgb24 = 0x000000u;
    float alpha = 0.0f;
    ID3D11ShaderResourceView* optionalTexture = nullptr;
};

// Fullscreen 2D alpha screen-fade pass matching RF Online DrawFadeScreen (sub_89CF40).
class ScreenFadePass final : public IDeviceResource
{
public:
    explicit ScreenFadePass(RenderDevice& device);
    ~ScreenFadePass() override;

    ScreenFadePass(const ScreenFadePass&) = delete;
    ScreenFadePass& operator=(const ScreenFadePass&) = delete;

    [[nodiscard]] core::Result<void> Initialize();
    [[nodiscard]] bool DrawFadeScreen(const ScreenFadeParams& params);

    // Packs (rgb24 & 0xFFFFFF) | (round(alpha * 255) << 24) identically to sub_89CF40.
    [[nodiscard]] static std::uint32_t PackFadeArgb(std::uint32_t rgb24, float alpha) noexcept;

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;
    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }

private:
    struct Gpu;

    RenderDevice& device_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Gpu> gpu_;
    bool initialized_ = false;
};

// Preview subject categories for CGUIPrev3DRenderWindow (equip / cash-shop / MAU / character).
enum class PreviewSubjectKind : std::uint8_t
{
    EquipmentItem = 0,
    CashShopItem = 1,
    MauUnit = 2,
    Character = 3
};

struct PreviewViewportConfig
{
    std::uint32_t width = 256u;
    std::uint32_t height = 256u;
    float fovDegrees = 45.0f;
    float cameraDistance = 12.0f;
    float cameraHeightOffset = 0.0f;
    bool drawBackdropTint = true;
    std::uint32_t backdropArgb = 0x80402000u; // -2143272896 in sub_6DDD50
};

// Offscreen 3D preview viewport matching CGUIPrev3DRenderWindow (sub_6DD930 / sub_6DD9A0 / sub_6DDC40 / sub_6DDD50).
class Offscreen3dPreviewViewport final : public IDeviceResource
{
public:
    explicit Offscreen3dPreviewViewport(RenderDevice& device);
    ~Offscreen3dPreviewViewport() override;

    Offscreen3dPreviewViewport(const Offscreen3dPreviewViewport&) = delete;
    Offscreen3dPreviewViewport& operator=(const Offscreen3dPreviewViewport&) = delete;

    [[nodiscard]] core::Result<void> Initialize(const PreviewViewportConfig& config = {});
    [[nodiscard]] core::Result<void> Resize(std::uint32_t width, std::uint32_t height);

    void SetSubject(PreviewSubjectKind kind, std::uint32_t modelId, float r = 0.74f, float g = 0.80f,
                    float b = 0.92f) noexcept;
    void SetRotationYaw(float yawDegrees) noexcept { yawDegrees_ = yawDegrees; }
    [[nodiscard]] float RotationYaw() const noexcept { return yawDegrees_; }

    // 1:1 mouse drag turntable handler (sub_6DD9A0: msgType 1=down inside rect, 2=drag move updates yaw).
    bool HandleMouseDrag(std::uint16_t msgType, std::int32_t mouseX, std::int32_t mouseY, std::int32_t winX,
                         std::int32_t winY, std::int32_t winW, std::int32_t winH) noexcept;

    [[nodiscard]] bool BeginRender();
    void DrawDefaultSubject(float elapsedSeconds = 0.0f);
    void EndRender();
    [[nodiscard]] bool RenderDefaultPreviewFrame(float elapsedSeconds = 0.0f);

    [[nodiscard]] std::uint32_t Width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t Height() const noexcept { return height_; }
    [[nodiscard]] ID3D11ShaderResourceView* ShaderResourceView() const noexcept;
    [[nodiscard]] core::Result<std::vector<std::uint8_t>> CaptureRgba(std::uint32_t& outWidth, std::uint32_t& outHeight);

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;
    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }

private:
    struct Gpu;

    [[nodiscard]] bool EnsureTargets();

    RenderDevice& device_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::unique_ptr<Gpu> gpu_;
    PreviewViewportConfig config_{};
    PreviewSubjectKind subjectKind_ = PreviewSubjectKind::EquipmentItem;
    std::uint32_t subjectModelId_ = 1u;
    float tintR_ = 0.74f;
    float tintG_ = 0.80f;
    float tintB_ = 0.92f;
    float yawDegrees_ = 18.0f;
    bool dragging_ = false;
    std::int32_t dragAnchorX_ = 0;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    bool initialized_ = false;
};
} // namespace synaptix::render
