#pragma once

#include "render/RenderDevice.h"

#include <cstdint>
#include <memory>

namespace synaptix::render
{
// Colour + depth target at a fraction of the back-buffer size; ResolveToBackBuffer stretches it to the full back
// buffer with linear filtering. Registers itself with the device; may outlive it (the device drops its GPU
// references on destruction), but must not be drawn with afterwards.
class SceneTarget final : public IDeviceResource
{
public:
    SceneTarget(RenderDevice& device, double scale);
    ~SceneTarget() override;
    SceneTarget(const SceneTarget&) = delete;
    SceneTarget& operator=(const SceneTarget&) = delete;

    [[nodiscard]] core::Result<void> Initialize();

    [[nodiscard]] static double ClampScale(double scale) noexcept;
    [[nodiscard]] static std::uint32_t ScaledSize(std::uint32_t backBufferSize, double scale) noexcept;

    void SetScale(double scale) noexcept { scale_ = ClampScale(scale); }
    [[nodiscard]] double Scale() const noexcept { return scale_; }
    [[nodiscard]] std::uint32_t Width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t Height() const noexcept { return height_; }

    [[nodiscard]] bool Begin(const float clearColor[4]);
    void ResolveToBackBuffer();

    void OnDeviceLost() noexcept override;
    [[nodiscard]] bool OnDeviceRestored(RenderDevice& device) override;

private:
    struct Gpu;

    [[nodiscard]] bool EnsureSurfaces();

    RenderDevice& device_;
    double scale_;
    std::shared_ptr<DeviceResourceRegistry> registry_;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::unique_ptr<Gpu> gpu_;
};
} // namespace synaptix::render
